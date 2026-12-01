#!/usr/bin/env python3
"""How a shader's #if / #elif expressions are evaluated (wallpaper64 2.8.42 resolves them itself: lexer sub_140166A90, parser
sub_140167E10 under sub_14016B0E0; this engine leaves them to glslang's preprocessor).

    shader_if_expressions.py make <out dir>        a loose scene directory, one image object per case
    shader_if_expressions.py read <png> [--we]     prints green (branch taken) or red per case

Every case is a fragment shader that is red and turns green inside `#if <expression>`; the cases are the corners of C's
expression grammar: undefined identifiers, defined(), division and modulo by zero, ternary, shifts, bit operators, hex and
float literals, negative numbers, #elif chains.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

PRE = ''
CASES = [
    ('undefined == 0', '', 'NOPE == 0'),
    ('undefined as bare value', '', 'NOPE'),
    ('defined(X) not defined', '', 'defined(NOPE)'),
    ('defined X defined', '#define X 1', 'defined(X) && X'),
    ('defined without parentheses', '#define X 1', 'defined X'),
    ('! and &&', '', '3 > 2 && !0'),
    ('modulo', '', '7 % 4 == 3'),
    ('ternary', '', '(1 ? 2 : 0) == 2'),
    ('shift', '', '(1 << 2) == 4'),
    ('bit and or xor', '', '((6 & 3) | 8) == 10 && (5 ^ 1) == 4'),
    ('tilde', '', '~0 == -1'),
    ('hex', '', '0x10 == 16'),
    ('float literal', '', '1.5 > 1'),
    ('negative', '', '-1 < 0'),
    ('macro with value 0', '#define A 0', 'A'),
    ('division by zero', '', '1 / 0'),
    ('modulo by zero', '', '1 % 0'),
    ('elif chain', '', '0\n#elif 1'),
    ('comparison chain', '', '1 < 2 < 3'),
    ('compare to a macro of a macro', '#define A 2\n#define B A', 'B == 2'),
    ('ternary is the whole value', '', '1 ? 0 : 0'),
    ('ternary of zero', '', '0 ? 1 : 1'),
    ('shift by 32', '', '1 << 32'),
    ('shift by a negative count', '', '1 << -1'),
    ('right shift keeps the sign', '', '(-8 >> 1) == -4'),
    ('add past int max', '', '2147483647 + 1 < 0'),
    ('literal past 32 bits', '', '4294967296 == 0'),
    ('comma ends the expression', '', '1 , 0'),
    ('single equals is skipped', '', '0 = 1'),
    ('operator without operand', '', '1 +'),
    ('block comment inside', '', '1 /* 0 */ && 2'),
    ('u suffix', '', '1u == 1'),
    ('f suffix on a float', '', '2.0f == 2'),
    ('hex with capitals', '', '0XfF == 255'),
    ('unary plus', '', '+ +1'),
    ('not not', '', '!!5 == 1'),
    ('negative modulo', '', '-7 % 3 == -1'),
    ('negative division', '', '-7 / 2 == -3'),
    ('comparisons as numbers', '', '(3 > 2) + (2 > 1) == 2'),
    ('or below and', '', '1 || 0 && 0'),
    ('equality below relational', '', '1 == 1 < 2'),
    ('and below or', '', '2 & 1 || 1'),
    ('macro with an expression', '#define N 1 + 1', 'N == 2'),
    ('function like macro', '#define F(x) 1', 'F(1)'),
    ('macro naming itself', '#define A A', 'A'),
    ('macro growing itself', '#define A A + 1', 'A == 99'),
    ('defined of a macro with 0', '#define A 0', 'defined(A)'),
    ('defined next to a macro name', '#define A B', 'defined(A) && !defined(B)'),
    ('name followed by parentheses', '', 'NOPE (1)'),
    ('empty expression', '', ''),
    ('hex digits then a name', '', '0x1g == 1'),
    ('octal looking literal', '', '010 == 10'),
    ('exponent literal', '', '1e1 == 1'),
]
COLUMNS = 9


def centre(i):
    return 110 + (i % COLUMNS) * 213, 1000 - (i // COLUMNS) * 180


def make(out):
    os.makedirs(out + '/materials', exist_ok=True)
    os.makedirs(out + '/models', exist_ok=True)
    os.makedirs(out + '/shaders/probe', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "if expressions", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    open(out + '/shaders/probe/col.vert', 'w').write("""
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
}
""")
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True}]
    for i, (label, pre, expression) in enumerate(CASES):
        shader = 'probe/col%d' % i
        open(out + '/shaders/%s.vert' % shader, 'w').write(open(out + '/shaders/probe/col.vert').read())
        open(out + '/shaders/%s.frag' % shader, 'w').write("""
uniform sampler2D g_Texture0; // {"hidden":true}
varying vec2 v_TexCoord;
%s
void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
	vec3 c = vec3(1.0, 0.0, 0.0);
#if %s
	c = vec3(0.0, 1.0, 0.0);
#endif
	gl_FragColor = vec4(c, albedo.a);
}
""" % (pre, expression))
        model, material = 'models/c%d.json' % i, 'materials/c%d.json' % i
        json.dump({"material": material, "autosize": False}, open(out + '/' + model, 'w'))
        json.dump({"passes": [{"shader": shader, "blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                               "depthwrite": "disabled", "textures": ["util/white"]}]},
                  open(out + '/' + material, 'w'), indent=1)
        x, y = centre(i)
        objects.append({"id": 10 + i, "name": "c%d" % i, "image": model, "size": "170 140", "origin": "%d %d 0" % (x, y),
                        "color": "1 1 1", "alpha": 1.0, "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    kx, ky = width / 1920.0, height / 1080.0
    for i, (label, _, expression) in enumerate(CASES):
        cx, cy = centre(i)
        r, g, b = pixels[int((1080 - cy) * ky), int(cx * kx)] / 255
        state = 'green' if g > 0.5 and r < 0.5 else 'red' if r > 0.5 and g < 0.5 else 'other %.2f %.2f %.2f' % (r, g, b)
        print('%-34s %s' % (label, state))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

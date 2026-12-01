#!/usr/bin/env python3
"""g_EffectModelViewProjectionMatrix in a middle effect pass, the way the workshop halftone effect uses it (3842167850 draws that layer
upside down here): the vertex shader makes sspos = ((M * a_Position).xy + 1) * 0.5 with sspos.y = 1 - sspos.y and the fragment shader
paints it, followed by a plain pass so the probe pass is not the last.

    effect_sspos.py make <outdir> [--last]     --last puts the probe pass after the plain one (the layer's final pass)
    effect_sspos.py read <png> [--we]     prints the colours at the sample points and what a top down screen position would give

Result 2026-11-19 (live WE under Wine against this engine, probe pass in the middle and as the last pass): live WE gives (0.25 0.75 0.25) at
25 % from the left, 75 % down, i.e. sspos is the top down screen position, in every layer; this engine gave green and blue swapped (its matrix was
made for upside down buffers) until `CPass` negated the y row. wallpaper64: the uniform (id 0x14, `sub_1400D8300`) is the stored matrix at renderer
state +2480 built by `sub_1401EBF60` from the layer's geometry with no y flip, and `sub_1400D5070` prepends `#define HLSL 1`.

Two image layers: A fills the 1920x1080 canvas, B (640x360, centre 1440 810, top right) lies over it. The fragment colour is
(sspos.x, sspos.y, 1 - sspos.y): when sspos is the top down screen position, red grows to the right, green grows downwards and blue upwards at
every pixel of both layers (B shows the screen position, not its own).
"""
import json
import os
import sys

import numpy as np
from PIL import Image

VERT = """uniform mat4 g_ModelViewProjectionMatrix;
uniform mat4 g_EffectModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
varying vec2 sspos;

void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	vec2 ndcSpace = mul(vec4(a_Position, 1.0), g_EffectModelViewProjectionMatrix).xy;
	sspos = (ndcSpace.xy + 1.0) * 0.5;
	sspos = vec2(sspos.x, 1.0 - sspos.y);
	v_TexCoord = a_TexCoord;
}
"""
FRAG = """varying vec2 v_TexCoord;
varying vec2 sspos;
uniform sampler2D g_Texture0;

void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
	gl_FragColor = vec4(sspos.x, sspos.y, 1.0 - sspos.y, albedo.a);
}
"""
PASS_FRAG = """varying vec2 v_TexCoord;
uniform sampler2D g_Texture0;

void main() {
	gl_FragColor = texSample2D(g_Texture0, v_TexCoord);
}
"""
PASS_VERT = """uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;

void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
}
"""
POINTS = [('A left bottom', 0.25, 0.75), ('A left top', 0.25, 0.25), ('A right bottom', 0.75, 0.75), ('A bottom', 0.5, 0.9),
          ('B upper left', 0.65, 0.15), ('B lower right', 0.85, 0.35), ('B centre', 0.75, 0.25)]


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if isinstance(data, str):
        open(path, 'w').write(data)
    else:
        json.dump(data, open(path, 'w'), indent=1)


def make(out, last=False):
    files = {
        'project.json': {"file": "scene.json", "type": "scene", "title": "effect sspos", "general": {"properties": {}}},
        'models/block.json': {"material": "materials/block.json", "autosize": False},
        'materials/block.json': {"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                                              "shader": "genericimage2", "textures": ["util/white"]}]},
        'shaders/effects/probe_sspos.frag': FRAG, 'shaders/effects/probe_sspos.vert': VERT,
        'shaders/effects/probe_plain.frag': PASS_FRAG, 'shaders/effects/probe_plain.vert': PASS_VERT,
    }
    for name in ('probe_sspos', 'probe_plain'):
        files['effects/%s/effect.json' % name] = {"name": name, "version": 1, "passes": [{"material": "materials/effects/%s.json" % name}],
                                                  "dependencies": ["materials/effects/%s.json" % name, "shaders/effects/%s.frag" % name,
                                                                   "shaders/effects/%s.vert" % name]}
        files['materials/effects/%s.json' % name] = {"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                                                                  "depthwrite": "disabled", "shader": "effects/%s" % name}]}

    def chain(first):
        probe = {"file": "effects/probe_sspos/effect.json", "id": first, "name": "p", "visible": True, "passes": [{"id": first + 1}]}
        plain = {"file": "effects/probe_plain/effect.json", "id": first + 2, "name": "q", "visible": True, "passes": [{"id": first + 3}]}
        return [plain, probe] if last else [probe, plain]
    layers = [{"id": 1, "name": "A", "image": "models/block.json", "origin": "960 540 0", "size": "1920 1080", "visible": True, "effects": chain(10)},
              {"id": 2, "name": "B", "image": "models/block.json", "origin": "1440 810 0", "size": "640 360", "visible": True, "effects": chain(20)}]
    files['scene.json'] = {"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                           "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                                       "cameraparallax": False}, "objects": layers}
    for rel, data in files.items():
        write(os.path.join(out, rel), data)


def read(path, we):
    img = Image.open(path).convert('RGB')
    if we:
        img = img.crop((4, 30, 1920, 1080))
    a = np.asarray(img).astype(float) / 255
    h, w = a.shape[:2]
    for label, fx, fy in POINTS:
        px = a[int(fy * h), int(fx * w)]
        print('%-16s got (%.2f %.2f %.2f)   top down screen position would give (%.2f %.2f %.2f)' % (label, *px, fx, fy, 1 - fy))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], '--last' in sys.argv)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
"""What an effect pass's vertex shader gets as a_Position and a_TexCoord, in live WE and in this engine (vertex mode of the transform,
skew and foliagesway effects moved the picture the other way round here: 2026-11-24 combo sweep, `transform:@MODE=1`).

    effect_quad.py make <outdir> [mid | last | first | none]
    effect_quad.py list
    effect_quad.py read <png> [--we]     one picture
    effect_quad.py read <we frame> <ours png>     both

Two 640 x 360 image layers on a 1920 x 1080 canvas, A at (480, 540) and B at (1440, 540), each with a probe effect followed by a plain pass.
The probe's vertex shader moves the quad with the model view projection matrix as usual and passes a_Position and a_TexCoord on; the
fragment shader paints them: A encodes the position in scene pixels (R = x / 1000 + 0.5, G = y / 1000 + 0.5, B = v), B encodes the position
as if it were clip space (R = x * 0.5 + 0.5, G = y * 0.5 + 0.5, B = v). `read` prints the colour near the four corners and the middle of each
layer (top left, top right, bottom left, bottom right as seen on screen) and the position and v they mean.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

VERT = """uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
varying vec3 v_Pos;

void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
	v_Pos = a_Position;
}
"""
FRAG = """// [COMBO] {"material":"scale","combo":"SCALE","default":0}
varying vec2 v_TexCoord;
varying vec3 v_Pos;
uniform sampler2D g_Texture0;

void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
#if SCALE == 0
	gl_FragColor = vec4(v_Pos.x * 0.001 + 0.5, v_Pos.y * 0.001 + 0.5, v_TexCoord.y, albedo.a);
#else
	gl_FragColor = vec4(v_Pos.x * 0.5 + 0.5, v_Pos.y * 0.5 + 0.5, v_TexCoord.y, albedo.a);
#endif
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
LAYERS = [('A pixels', 480), ('B clip', 1440)]
SPOTS = [('top left', 0.08, 0.1), ('top right', 0.92, 0.1), ('bottom left', 0.08, 0.9), ('bottom right', 0.92, 0.9), ('middle', 0.5, 0.5)]


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if isinstance(data, str):
        open(path, 'w').write(data)
    else:
        json.dump(data, open(path, 'w'), indent=1)


def make(out, case='mid'):
    """mid: probe effect then a plain one (the probe is an intermediate pass), last: plain then probe (the layer's last pass), first: the probe is
    the layer's material shader (its first pass) with a plain effect after it, none: the probe as material, no effects at all"""
    files = {
        'project.json': {"file": "scene.json", "type": "scene", "title": "effect quad " + case, "general": {"properties": {}}},
        'shaders/effects/probe_quad.frag': FRAG, 'shaders/effects/probe_quad.vert': VERT,
        'shaders/effects/probe_plain.frag': PASS_FRAG, 'shaders/effects/probe_plain.vert': PASS_VERT,
        'shaders/probe_quadmat.frag': FRAG, 'shaders/probe_quadmat.vert': VERT,
    }
    for name in ('probe_quad', 'probe_plain'):
        files['effects/%s/effect.json' % name] = {"name": name, "version": 1, "passes": [{"material": "materials/effects/%s.json" % name}],
                                                  "dependencies": ["materials/effects/%s.json" % name, "shaders/effects/%s.frag" % name,
                                                                   "shaders/effects/%s.vert" % name]}
        files['materials/effects/%s.json' % name] = {"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                                                                  "depthwrite": "disabled", "shader": "effects/%s" % name}]}
    layers = []
    for i, (label, x) in enumerate(LAYERS):
        first = 10 + i * 10
        base_probe = case in ('first', 'none')
        files['models/block%d.json' % i] = {"material": "materials/block%d.json" % i, "autosize": False}
        files['materials/block%d.json' % i] = {"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                                                           "shader": "probe_quadmat" if base_probe else "genericimage2",
                                                           "combos": {"SCALE": i} if base_probe else {}, "textures": ["util/white"]}]}
        probe = {"file": "effects/probe_quad/effect.json", "id": first, "name": "p", "visible": True, "passes": [{"id": first + 1, "combos": {"SCALE": i}}]}
        plain = {"file": "effects/probe_plain/effect.json", "id": first + 2, "name": "q", "visible": True, "passes": [{"id": first + 3}]}
        effects = {'mid': [probe, plain], 'last': [plain, probe], 'first': [plain], 'none': []}[case]
        layers.append({"id": 1 + i, "name": label, "image": "models/block%d.json" % i, "origin": "%d 540 0" % x, "size": "640 360", "visible": True,
                       "effects": effects})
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
    for i, (label, x) in enumerate(LAYERS):
        for spot, fx, fy in SPOTS:
            sx = (x - 320 + fx * 640) / 1920.0
            sy = (540 - 180 + fy * 360) / 1080.0
            r, g, b = a[int(sy * h), int(sx * w)]
            if i == 0:
                pos = ((r - 0.5) * 1000, (g - 0.5) * 1000)
            else:
                pos = ((r - 0.5) * 2, (g - 0.5) * 2)
            print('%-9s %-13s colour (%.2f %.2f %.2f)  a_Position (%.2f %.2f)  v %.2f' % (label, spot, r, g, b, pos[0], pos[1], b))


if __name__ == '__main__':
    if sys.argv[1:2] == ['list']:
        print('mid last first none')
    elif len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else 'mid')
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        print('--- live WE')
        read(sys.argv[2], True)
        print('--- ours')
        read(sys.argv[3], False)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

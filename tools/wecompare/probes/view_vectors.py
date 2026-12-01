#!/usr/bin/env python3
"""g_ViewRight, g_ViewUp, g_ViewForward and g_EyePosition in an effect pass of a 2D scene (2839476907's atmosphere builds its view ray from them).

    view_vectors.py make <outdir> [--up "x y z"] [--signed]
    view_vectors.py read <png>      prints the colour at the centre

The effect's fragment shader writes (g_ViewRight.x, g_ViewUp.y, -g_ViewForward.z, g_EyePosition.z / 2000), so a 2D scene whose camera looks
down -z with x right and y up (the eye 2000 units out) gives (1, 1, 1, 1). WE binds all of them for every pass (wallpaper64.exe
sub_1400D8300 ids 0x1A to 0x1C and +104); without them the colour is (0, 0, 0).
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
void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
}
"""
FRAG = """// [COMBO] {"material":"signed","combo":"SIGNED","type":"options","default":0}
uniform sampler2D g_Texture0;
uniform vec3 g_EyePosition;
uniform vec3 g_ViewForward;
uniform vec3 g_ViewUp;
uniform vec3 g_ViewRight;
varying vec2 v_TexCoord;
void main() {
#if SIGNED
	gl_FragColor = vec4(g_ViewRight.xy * 0.5 + 0.5, g_ViewUp.x * 0.5 + 0.5, g_EyePosition.z / 2000.0);
#else
	gl_FragColor = vec4(g_ViewRight.x, g_ViewUp.y, -g_ViewForward.z, g_EyePosition.z / 2000.0);
#endif
}
"""


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, 'w').write(text)


def make(out, up="0 1 0", signed=False):
    json.dump({"file": "scene.json", "type": "scene", "title": "view vectors", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    write(out + '/shaders/effects/viewvec.vert', VERT)
    write(out + '/shaders/effects/viewvec.frag', FRAG)
    write(out + '/materials/effects/viewvec.json', json.dumps({"passes": [{"shader": "effects/viewvec", "blending": "normal", "depthtest": "disabled",
                                                                          "depthwrite": "disabled", "cullmode": "nocull"}]}))
    effect_pass = {"id": 3, "combos": {"SIGNED": 1}} if signed else {"id": 3}
    write(out + '/effects/viewvec/effect.json', json.dumps({"name": "viewvec", "passes": [{"material": "materials/effects/viewvec.json"}],
                                                           "dependencies": ["materials/effects/viewvec.json"]}))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": up},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False},
               "objects": [{"id": 1, "name": "fx", "image": "models/util/fullscreenlayer.json", "origin": "960 540 0", "visible": True,
                            "effects": [{"id": 2, "name": "", "file": "effects/viewvec/effect.json", "visible": True,
                                         "passes": [effect_pass]}]}]},
              open(out + '/scene.json', 'w'), indent=1)


def read(path):
    img = np.asarray(Image.open(path).convert('RGB'))
    h, w = img.shape[:2]
    print(tuple(int(v) for v in img[h // 2, w // 2]))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        os.makedirs(sys.argv[2], exist_ok=True)
        up = sys.argv[sys.argv.index('--up') + 1] if '--up' in sys.argv else '0 1 0'
        make(sys.argv[2], up, '--signed' in sys.argv)
    elif len(sys.argv) == 3 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        sys.exit(__doc__)

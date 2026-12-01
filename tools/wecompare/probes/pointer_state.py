#!/usr/bin/env python3
"""What a shader sees in g_PointerPosition and g_PointerState (wallpaper64 2.8.42 `sub_1400D8300` ids 105 and 106), in live
Wallpaper Engine and in this engine.

    pointer_state.py make <outdir>        writes the scene
    pointer_state.py plan we|ours held|free   the pointer plan: `we_cursor.sh`'s argument, or ours' LWE_HEADLESS_CURSOR_PATH
    pointer_state.py read <png> [--we]    prints both tiles' colours

Two solid-size tiles (left x 480, right x 1440, y 700) whose shader writes
  left   (g_PointerPosition.x, g_PointerPosition.y, 0)
  right  (g_PointerState.x, g_PointerState.y, g_PointerState.z)
The decompile says g_PointerState = (b, b, b && !last, 0) with b the left button (renderer +164 bit 0) and `last` the button
at the end of the previous frame, so while the button is held the right tile is yellow (1 1 0) and z is only 1 on the frame of
the press. `free` leaves the pointer at (0.25, 0.25 from the top left) with no button, `held` presses at (0.75, 0.75).
"""
import json
import os
import sys

import numpy as np
from PIL import Image

TILES = [(480, 700), (1440, 700)]
POINTS = {'free': (0.25, 0.25, False), 'held': (0.75, 0.75, True)}


def make(out):
    for d in ('materials', 'models', 'shaders/probe'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "pointer state", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    vert = """
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
}
"""
    frags = {
        'pos': "uniform vec2 g_PointerPosition;\nvec3 value() { return vec3(g_PointerPosition.x, g_PointerPosition.y, 0.0); }",
        'state': "uniform vec4 g_PointerState;\nvec3 value() { return g_PointerState.xyz; }",
    }
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True}]
    for i, (name, body) in enumerate(frags.items()):
        open('%s/shaders/probe/%s.vert' % (out, name), 'w').write(vert)
        open('%s/shaders/probe/%s.frag' % (out, name), 'w').write("""
uniform sampler2D g_Texture0; // {"hidden":true}
varying vec2 v_TexCoord;
%s
void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
	gl_FragColor = vec4(value(), albedo.a);
}
""" % body)
        model, material = 'models/%s.json' % name, 'materials/%s.json' % name
        json.dump({"material": material, "autosize": False}, open(out + '/' + model, 'w'))
        json.dump({"passes": [{"shader": 'probe/' + name, "blending": "normal", "cullmode": "nocull",
                               "depthtest": "disabled", "depthwrite": "disabled", "textures": ["util/white"]}]},
                  open(out + '/' + material, 'w'), indent=1)
        x, y = TILES[i]
        objects.append({"id": 10 + i, "name": name, "image": model, "size": "400 300", "origin": "%d %d 0" % (x, y),
                        "color": "1 1 1", "alpha": 1.0, "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


def plan(kind, case):
    fx, fy, down = POINTS[case]
    if kind == 'we':
        # screen pixels of the rig's 1920x1058 window at +4+30
        return '%d,%d%s' % (4 + fx * 1916, 30 + fy * 1050, ',d' if down else '')
    return '0:%.5f,%.5f%s' % (fx, 1 - fy, ',d' if down else '')


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    kx, ky = width / 1920.0, height / 1080.0
    for name, (x, y) in zip(('position', 'state'), TILES):
        r, g, b = pixels[int((1080 - y) * ky), int(x * kx)] / 255
        print('%-9s rgb %.2f %.2f %.2f' % (name, r, g, b))


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'plan':
        print(plan(sys.argv[2], sys.argv[3]))
    elif len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

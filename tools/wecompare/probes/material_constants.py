#!/usr/bin/env python3
"""Do the constants of an image object's own material run their animation or script, in live Wallpaper Engine and in
this engine? (Model materials and effect constants do; this is the third place a constant can sit.)

    material_constants.py make <outdir>        writes the scene (one block per case, custom shader `probe/mat`)
    material_constants.py read <png> [--we]    prints each block's colour

Blocks (an ordinary image object whose material pass has the constant `v`, a vec4 the shader paints):
  0 static red                       control
  1 `animation` red -> blue, mirror, 2 s
  2 `script` that returns a green Vec4
  3 `script` that switches between red and green with engine.runtime (every second)
  4 an animated `color` property of a solid layer (control that the capture sees animations)
Grab several frames some time apart: a static block keeps its colour, an animated one changes.
"""
import json, os, sys
import numpy as np
from PIL import Image

LABELS = ['static red', 'animation red->blue', 'script green', 'script runtime red/green', 'animated color property']


def centre(i):
    return 360 + (i % 3) * 600, 780 - (i // 3) * 420


def key(frame, value):
    return {"frame": frame, "value": value, "back": {"enabled": False, "x": 0, "y": 0},
            "front": {"enabled": False, "x": 0, "y": 0}}


def animation(start, end, length=60):
    options = {"fps": 30, "length": length, "mode": "mirror", "name": "", "wraploop": False}
    return {"c%d" % c: [key(0, start[c]), key(length, end[c])] for c in range(len(start))} | {"options": options,
                                                                                                "relative": False}


SCRIPT_GREEN = "'use strict';\nexport function update(value) {\n  return new Vec4(0, 1, 0, 1);\n}\n"
SCRIPT_RUNTIME = ("'use strict';\nexport function update(value) {\n"
                  "  return (Math.floor(engine.runtime) % 2 === 0) ? new Vec4(1, 0, 0, 1) : new Vec4(0, 1, 0, 1);\n}\n")


def make(out):
    for d in ('materials', 'models', 'shaders/probe'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "material constants", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    open(out + '/shaders/probe/mat.vert', 'w').write("""
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
}
""")
    open(out + '/shaders/probe/mat.frag', 'w').write("""
uniform sampler2D g_Texture0; // {"hidden":true}
uniform vec4 g_V; // {"material":"v","label":"v","default":"0.5 0.5 0.5 1"}
varying vec2 v_TexCoord;
void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
	gl_FragColor = vec4(g_V.rgb, albedo.a);
}
""")
    json.dump({"material": "materials/probe_mat_0.json", "autosize": False}, open(out + '/models/probe_mat_0.json', 'w'))
    constants = [
        "1 0 0 1",
        {"value": "1 0 0 1", "animation": animation([1, 0, 0, 1], [0, 0, 1, 1])},
        {"value": "0.5 0.5 0.5 1", "script": SCRIPT_GREEN, "scriptproperties": {}},
        {"value": "0.5 0.5 0.5 1", "script": SCRIPT_RUNTIME, "scriptproperties": {}},
    ]
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True}]
    for i, constant in enumerate(constants):
        json.dump({"material": "materials/probe_mat_%d.json" % i, "autosize": False},
                  open(out + '/models/probe_mat_%d.json' % i, 'w'))
        json.dump({"passes": [{"shader": "probe/mat", "blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                               "depthwrite": "disabled", "textures": ["util/white"],
                               "constantshadervalues": {"v": constant}}]},
                  open(out + '/materials/probe_mat_%d.json' % i, 'w'), indent=1)
        x, y = centre(i)
        objects.append({"id": 10 + i, "name": "b%d" % i, "image": "models/probe_mat_%d.json" % i, "size": "300 300",
                        "origin": "%d %d 0" % (x, y), "color": "1 1 1", "alpha": 1.0, "visible": True})
    x, y = centre(4)
    objects.append({"id": 20, "name": "b4", "image": "models/util/solidlayer.json", "size": "300 300",
                    "origin": "%d %d 0" % (x, y), "alpha": 1.0, "visible": True,
                    "color": {"value": "1 0 0", "animation": animation([1, 0, 0], [0, 0, 1])}})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    kx, ky = width / 1920.0, height / 1080.0
    for i, label in enumerate(LABELS):
        cx, cy = centre(i)
        r, g, b = pixels[int((1080 - cy) * ky), int(cx * kx)] / 255
        print('%-26s rgb %.2f %.2f %.2f' % (label, r, g, b))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

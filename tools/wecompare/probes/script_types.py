#!/usr/bin/env python3
"""What types scripts see, in live Wallpaper Engine and in this engine.

    script_types.py make <outdir>        writes the scene
    script_types.py read <png> [--we]    prints each block's colour

Blocks (a solid layer each, 300x300, the colour is the answer):
  0 `color` script: green when `value` has no `w` (a Vec3), red when it has one (a Vec4)
  1 the same through the layer API (`thisScene.getLayer ('b0').color`)
  2 the same for `scale` (a Vec3 by definition, the control)
  3 the constant `v` of an image object's own material, script returns (1 when `thisObject` is an object,
    how many members it and its prototype have / 20, 1 when it has a `name` equal to the layer's, 1)
"""
import json, os, sys
import numpy as np
from PIL import Image

LABELS = ['color: w in value', 'color: w in layer.color', 'scale: w in layer.scale', 'material constant thisObject']


def centre(i):
    return 360 + (i % 3) * 600, 780 - (i // 3) * 420


FLAG = "'use strict';\nexport function update(value) {\n  return %s ? new Vec3(1, 0, 0) : new Vec3(0, 1, 0);\n}\n"
THIS = """'use strict';
export function update(value) {
  if (typeof thisObject !== 'object' || thisObject === null) return new Vec4(0, 0, 0, 1);
  let names = new Set();
  for (let o = thisObject; o && o !== Object.prototype; o = Object.getPrototypeOf(o)) Object.getOwnPropertyNames(o).forEach(n => names.add(n));
  console.log('THISOBJECT ' + [...names].join(','));
  return new Vec4(1, Math.min(1, names.size / 20), ('name' in thisObject && thisObject.name === 'b3') ? 1 : 0, 1);
}
"""


def make(out):
    for d in ('materials', 'models', 'shaders/probe'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "script types", "general": {"properties": {}}},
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
    json.dump({"material": "materials/probe_mat.json", "autosize": False}, open(out + '/models/probe_mat.json', 'w'))
    json.dump({"passes": [{"shader": "probe/mat", "blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                           "depthwrite": "disabled", "textures": ["util/white"],
                           "constantshadervalues": {"v": {"value": "0.5 0.5 0.5 1", "script": THIS,
                                                          "scriptproperties": {}}}}]},
              open(out + '/materials/probe_mat.json', 'w'), indent=1)
    solid = "models/util/solidlayer.json"
    objects = [{"id": 1, "name": "bg", "image": solid, "size": "1920 1080", "origin": "960 540 0", "color": "0 0 0",
                "alpha": 1.0, "visible": True}]
    blocks = [
        {"name": "b0", "color": {"script": FLAG % "('w' in value)", "scriptproperties": {}, "value": "0.5 0.5 0.5"}},
        {"name": "b1", "color": {"script": FLAG % "('w' in thisScene.getLayer('b0').color)", "scriptproperties": {},
                                  "value": "0.5 0.5 0.5"}},
        {"name": "b2", "color": {"script": FLAG % "('w' in thisScene.getLayer('b2').scale)", "scriptproperties": {},
                                  "value": "0.5 0.5 0.5"}, "scale": "1 1 1"},
    ]
    for i, block in enumerate(blocks):
        x, y = centre(i)
        objects.append(dict({"id": 10 + i, "image": solid, "size": "300 300", "origin": "%d %d 0" % (x, y),
                             "alpha": 1.0, "visible": True}, **block))
    x, y = centre(3)
    objects.append({"id": 13, "name": "b3", "image": "models/probe_mat.json", "size": "300 300",
                    "origin": "%d %d 0" % (x, y), "color": "1 1 1", "alpha": 1.0, "visible": True})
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
        print('%-30s rgb %.2f %.2f %.2f' % (label, r, g, b))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

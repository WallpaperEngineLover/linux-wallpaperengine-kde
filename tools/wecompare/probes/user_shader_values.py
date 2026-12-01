#!/usr/bin/env python3
"""Does a material pass's `usershadervalues` ({constant: property}) bind the constant to a user property, in live Wallpaper
Engine and in this engine? (sub_140154480 turns each entry into constantshadervalues[constant] = {user: property, value: the
constant's old value}.)

    user_shader_values.py make <root>     writes <root>/9000031 (scene) and <root>/9000032 (preset: tint = 0 1 0)
    user_shader_values.py read <png> [--we]

Blocks, each an image object whose material pass shows the vec3 constant `c` as its colour (property `tint` is 1 0 0 by default,
the preset makes it green):
  0 constant 0 0 1, no binding                                (blue)
  1 constantshadervalues c = {user: tint, value: 0 0 1}       (the known binding, green with the preset)
  2 constant 0 0 1 and usershadervalues {c: tint}             (green when the shorthand works)
  3 constantshadervalues c = {value: 0 0 1} and usershadervalues {c: tint}
"""
import json, os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import user_texture_cover as base

LABELS = ['plain constant', 'constantshadervalues user binding', 'usershadervalues shorthand', 'object value + shorthand']


def centre(i):
    return 360 + (i % 3) * 600, 780 - (i // 3) * 420


def make(root):
    out, preset = root + '/9000031', root + '/9000032'
    for d in ('materials', 'models', 'shaders/probe'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    os.makedirs(preset, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "user shader values",
               "general": {"properties": {"tint": {"type": "color", "value": "1 0 0", "text": "tint", "order": 1}}}},
              open(out + '/project.json', 'w'), indent=1)
    json.dump({"title": "user shader values preset", "dependency": "9000031", "contentrating": "Everyone", "tags": [],
               "visibility": "private", "preset": {"tint": "0 1 0"}}, open(preset + '/project.json', 'w'), indent=1)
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
    open(out + '/shaders/probe/col.frag', 'w').write("""
uniform sampler2D g_Texture0; // {"hidden":true}
uniform vec3 g_C; // {"material":"c","label":"c","default":"0.5 0.5 0.5"}
varying vec2 v_TexCoord;
void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
	gl_FragColor = vec4(g_C, albedo.a);
}
""")
    variants = [
        ({"c": "0 0 1"}, None),
        ({"c": {"user": "tint", "value": "0 0 1"}}, None),
        ({"c": "0 0 1"}, {"c": "tint"}),
        ({"c": {"value": "0 0 1"}}, {"c": "tint"}),
    ]
    files = ['scene.json']
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080", "origin": "960 540 0",
                "color": "0 0 0", "alpha": 1.0, "visible": True}]
    for i, (constants, user) in enumerate(variants):
        model, material = 'models/col_%d.json' % i, 'materials/col_%d.json' % i
        json.dump({"material": material, "autosize": False}, open(out + '/' + model, 'w'))
        pas = {"shader": "probe/col", "blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
               "depthwrite": "disabled", "textures": ["util/white"], "constantshadervalues": constants}
        if user:
            pas["usershadervalues"] = user
        json.dump({"passes": [pas]}, open(out + '/' + material, 'w'), indent=1)
        files += [model, material]
        x, y = centre(i)
        objects.append({"id": 10 + i, "name": "b%d" % i, "image": model, "size": "300 300", "origin": "%d %d 0" % (x, y),
                        "color": "1 1 1", "alpha": 1.0, "visible": True})
    files += ['shaders/probe/col.vert', 'shaders/probe/col.frag']
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)
    base.pack(out, [f for f in files if not f.startswith('shaders/')])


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
        print('%-36s rgb %.2f %.2f %.2f' % (label, r, g, b))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

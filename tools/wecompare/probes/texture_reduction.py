#!/usr/bin/env python3
"""What WE's render scale 2 (general.resolution half / quarter, wallpaper64 `sub_14017E6F0`) does to a texture that has mip levels.

    texture_reduction.py make <outdir>        writes the scene (needs a compiled checker.tex, see below)
    texture_reduction.py read <png> [--we]    prints what each tile shows

The decompile (`sub_14015C8D0`, load flags 6 instead of 4) says the loader skips mip 0 of every image that has more than one
level at scale 2 and halves the sprite sheet frames, leaving the TEXI size alone. This scene shows what it means:
  tile 0  the 512x512 one pixel checker (compiled by the real resourcecompiler64 with mip levels) drawn 1:1: the checker when
          mip 0 is used, flat grey when the picture comes from level 1 (every 2x2 block of a one pixel checker averages grey)
  tile 1  g_Texture0Resolution.xy as colour (x, y in units of 1/1024)
  tile 2  g_Texture0Resolution.zw as colour
  tile 3  a texture without mip levels (the compiler's `nomip`) drawn like tile 0: unchanged at any scale

`make` needs `materials/checker.tex` and `materials/flat.tex`: `texture_reduction.py pictures <dir>` writes the two source pictures,
`wine/we_compile.sh tex <dir>/checker.png <outdir>/materials/checker.tex` and the same for flat.png with a tex-json of
{"nomip": true} compile them. WE's side needs `general.user.resolution` of the rig's config.json (both users) set to full, half
or quarter (a 1920x1080 scene: quarter always reduces, half does not), this engine takes `--resolution`.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

TILES = [(480, 790), (1440, 790), (480, 270), (1440, 270)]
SIZE = 512


def pictures(out):
    os.makedirs(out, exist_ok=True)
    y, x = np.mgrid[0:512, 0:512]
    checker = (((x + y) % 2) * 255).astype(np.uint8)
    Image.fromarray(np.stack([checker, checker, checker, np.full_like(checker, 255)], 2), 'RGBA').save(out + '/checker.png')
    Image.fromarray(np.stack([checker, checker, checker, np.full_like(checker, 255)], 2), 'RGBA').save(out + '/flat.png')
    json.dump({"nomip": True}, open(out + '/flat.png.tex-json', 'w'))


def make(out):
    for d in ('materials', 'models', 'shaders/probe'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "texture reduction", "general": {"properties": {}}},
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
        'xy': "uniform vec4 g_Texture0Resolution;\nvec3 value(vec2 uv) { return vec3(g_Texture0Resolution.x / 1024.0, g_Texture0Resolution.y / 1024.0, 0.0); }",
        'zw': "uniform vec4 g_Texture0Resolution;\nvec3 value(vec2 uv) { return vec3(g_Texture0Resolution.z / 1024.0, g_Texture0Resolution.w / 1024.0, 0.0); }",
    }
    for name, body in frags.items():
        open('%s/shaders/probe/%s.vert' % (out, name), 'w').write(vert)
        open('%s/shaders/probe/%s.frag' % (out, name), 'w').write("""
uniform sampler2D g_Texture0; // {"hidden":true}
varying vec2 v_TexCoord;
%s
void main() {
	gl_FragColor = vec4(value(v_TexCoord), 1.0);
}
""" % body)
    plans = [('models/t0', 'genericimage2', 'checker'), ('models/t1', 'probe/xy', 'checker'), ('models/t2', 'probe/zw', 'checker'),
             ('models/t3', 'genericimage2', 'flat')]
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0.2 0.2 0.8", "alpha": 1.0, "visible": True}]
    for i, (model, shader, texture) in enumerate(plans):
        json.dump({"material": "materials/t%d.json" % i, "autosize": False}, open(out + '/%s.json' % model, 'w'))
        json.dump({"passes": [{"shader": shader, "blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                               "depthwrite": "disabled", "textures": [texture]}]},
                  open(out + '/materials/t%d.json' % i, 'w'), indent=1)
        x, y = TILES[i]
        objects.append({"id": 10 + i, "name": "t%d" % i, "image": model + '.json', "size": "%d %d" % (SIZE, SIZE),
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
    for i, label in enumerate(['mip texture, 1:1', 'Texture0Resolution.xy * 1024', 'Texture0Resolution.zw * 1024', 'no mip texture, 1:1']):
        cx, cy = TILES[i]
        patch = pixels[int((1080 - cy) * ky) - 20:int((1080 - cy) * ky) + 20, int(cx * kx) - 20:int(cx * kx) + 20]
        r, g, b = patch.reshape(-1, 3).mean(0) / 255
        spread = patch.std()
        if i in (1, 2):
            print('%-30s %.0f x %.0f' % (label, r * 1024, g * 1024))
        else:
            print('%-30s mean %.2f, spread %.1f (checker about 127, flat grey under 10)' % (label, (r + g + b) / 3, spread))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'pictures':
        pictures(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        print(__doc__)

#!/usr/bin/env python3
"""colorBlendMode 31 (linear dodge) of image layers in live WE and in this engine, over Knight's background: plain tiles
with alpha below one and at one, a shrunken copy of the detailed background (mip sampling), a tile with a single pass
effect (tint, composited through the layer buffer), a tile read by fog-free copy paths, two overlapping tiles, and mode 0
controls next to them.

    linear_dodge.py make <outdir>
    linear_dodge.py read <we frame> <ours png>     per case mean difference
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'

# name, centre x, centre y (scene, y up), half width, half height
CASES = [
    ('tile a0.8', 200, 880, 80, 90),
    ('tile a1', 450, 880, 80, 90),
    ('tile mode0', 700, 880, 80, 90),
    ('picture small', 1050, 860, 200, 112),
    ('picture small mode0', 1500, 860, 200, 112),
    ('tint effect', 200, 560, 80, 90),
    ('tint effect mode0', 450, 560, 80, 90),
    ('overlap', 780, 560, 130, 90),
    ('picture half', 1350, 520, 240, 135),
    ('tile brightness', 200, 240, 80, 90),
    ('black a0.5', 700, 240, 80, 90),
    ('black a1', 950, 240, 80, 90),
    ('black picture a0.5', 1300, 200, 160, 90),
    ('black tint a0.5', 1650, 240, 80, 90),
]


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "linear dodge", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    os.makedirs(out + '/models', exist_ok=True)
    os.makedirs(out + '/materials', exist_ok=True)
    json.dump({"autosize": False, "material": "materials/tile.json"}, open(out + '/models/tile.json', 'w'))
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericimage2", "combos": {"version": 2}, "textures": ["util/white"]}]}, open(out + '/materials/tile.json', 'w'))
    bg = "models/centurion 1080p.json"
    tint = [{"file": "effects/tint/effect.json", "id": 900, "name": "", "visible": True,
             "passes": [{"id": 901, "constantshadervalues": {"color": "0.2 0.6 1.0", "blend": 0.7}}]}]
    objects = [{"id": 13, "name": "bg", "image": bg, "origin": "960 540 0", "size": "1920 1080", "visible": True}]

    def obj(i, name, image, x, y, w, h, mode, **extra):
        o = {"id": 100 + i, "name": name, "image": image, "origin": "%d %d 0" % (x, y), "size": "%d %d" % (w, h),
             "colorBlendMode": mode, "visible": True}
        o.update(extra)
        objects.append(o)

    tile = dict(color="0.85 0.45 0.2", alpha=0.8)
    obj(0, 'a08', 'models/tile.json', 200, 880, 160, 180, 31, **tile)
    obj(1, 'a1', 'models/tile.json', 450, 880, 160, 180, 31, color="0.85 0.45 0.2", alpha=1.0)
    obj(2, 'm0', 'models/tile.json', 700, 880, 160, 180, 0, **tile)
    obj(3, 'pic', bg, 1050, 860, 400, 225, 31, alpha=0.9)
    obj(4, 'pic0', bg, 1500, 860, 400, 225, 0, alpha=0.9)
    obj(5, 'tint', 'models/tile.json', 200, 560, 160, 180, 31, effects=tint, **tile)
    obj(6, 'tint0', 'models/tile.json', 450, 560, 160, 180, 0, effects=tint, **tile)
    obj(7, 'ov1', 'models/tile.json', 730, 560, 160, 180, 31, color="0.2 0.5 0.85", alpha=0.7)
    obj(8, 'ov2', 'models/tile.json', 830, 560, 160, 180, 31, color="0.7 0.2 0.3", alpha=0.7)
    obj(9, 'pichalf', bg, 1350, 520, 480, 270, 31, alpha=0.6, color="0.6 0.9 1.0")
    obj(10, 'bright', 'models/tile.json', 200, 240, 160, 180, 31, color="0.5 0.5 0.5", alpha=0.8, brightness=2.0)
    obj(11, 'black', 'models/tile.json', 1180, 200, 1400, 300, 0, color="0 0 0", alpha=1.0)
    obj(12, 'ba05', 'models/tile.json', 700, 240, 160, 180, 31, color="0.85 0.45 0.2", alpha=0.5)
    obj(13, 'ba1', 'models/tile.json', 950, 240, 160, 180, 31, color="0.85 0.45 0.2", alpha=1.0)
    obj(14, 'bpic', bg, 1300, 200, 320, 180, 31, alpha=0.5)
    obj(15, 'btint', 'models/tile.json', 1650, 240, 160, 180, 31, effects=tint, color="0.85 0.45 0.2", alpha=0.5)
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for name, x, y, hw, hh in CASES:
        x0, x1 = int((x - hw + 6) * kx), int((x + hw - 6) * kx)
        y0, y1 = int((1080 - y - hh + 6) * ky), int((1080 - y + hh - 6) * ky)
        d = np.abs(a[y0:y1, x0:x1] - b[y0:y1, x0:x1])
        print('%-20s mean diff %6.2f  p99 %6.1f  WE %s  ours %s' % (name, d.mean(), np.percentile(d.max(2), 99),
              a[y0:y1, x0:x1].mean((0, 1)).round(0), b[y0:y1, x0:x1].mean((0, 1)).round(0)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)
        sys.exit(1)

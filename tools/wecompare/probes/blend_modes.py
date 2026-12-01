#!/usr/bin/env python3
"""Every colorBlendMode (0 to 35) of an image layer over Knight's background in live WE and in this engine: a grid of solid
tiles, each with its own mode, a colour and an alpha below one, drawn over a picture with many tones.

    blend_modes.py make <outdir>
    blend_modes.py read <we frame> <ours png>     per tile mean difference
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
COLS, ROWS, MODES = 9, 4, 36


def centre(i):
    return 110 + (i % COLS) * 200, 880 - (i // COLS) * 250


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "blend modes", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    os.makedirs(out + '/models', exist_ok=True)
    os.makedirs(out + '/materials', exist_ok=True)
    json.dump({"autosize": False, "material": "materials/tile.json"}, open(out + '/models/tile.json', 'w'))
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericimage2", "combos": {"version": 2}, "textures": ["util/white"]}]}, open(out + '/materials/tile.json', 'w'))
    objects = [{"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True}]
    for mode in range(MODES):
        x, y = centre(mode)
        objects.append({"id": 100 + mode, "name": "t%d" % mode, "image": "models/tile.json", "origin": "%d %d 0" % (x, y),
                        "size": "170 200", "color": "0.85 0.45 0.2", "alpha": 0.8, "colorBlendMode": mode, "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for mode in range(MODES):
        x, y = centre(mode)
        x0, x1, y0, y1 = int((x - 70) * kx), int((x + 70) * kx), int((1080 - y - 80) * ky), int((1080 - y + 80) * ky)
        d = np.abs(a[y0:y1, x0:x1] - b[y0:y1, x0:x1])
        print('mode %2d  mean diff %6.2f  WE %s  ours %s' % (mode, d.mean(), a[y0:y1, x0:x1].mean((0, 1)).round(0), b[y0:y1, x0:x1].mean((0, 1)).round(0)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

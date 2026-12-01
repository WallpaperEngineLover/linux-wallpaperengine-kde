#!/usr/bin/env python3
"""Solid layers (models/util/solidlayer.json, the `flat` shader) over Knight's background, one variation per tile, for live WE on real
Windows (the VM: live WE under Wine does not draw them) and this engine.

    solid_layers.py make <outdir>
    solid_layers.py read <windows client png> <ours png>    both at the VM window's size (RENDER_SIZE=1284x781 render_ours.sh)

The window shows the scene scaled to fill its height and cropped left and right, `read` maps the tiles the same way and prints the
mean difference per tile (the taskbar covers the bottom of the client, tiles reaching it are skipped).
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
SOLID = "models/util/solidlayer.json"
COLS = 5
CELLS = [
    ("red", {"color": "1 0 0"}),
    ("green", {"color": "0.2 0.8 0.4"}),
    ("alpha .5", {"color": "1 0 0", "alpha": 0.5}),
    ("alpha .2 black", {"color": "0 0 0", "alpha": 0.2}),
    ("blend mode 5", {"color": "0.9 0.4 0.1", "alpha": 0.8, "colorBlendMode": 5}),
    ("blend mode 9", {"color": "0.9 0.4 0.1", "alpha": 0.8, "colorBlendMode": 9}),
    ("rotated", {"color": "0.1 0.4 1", "angles": "0 0 0.5"}),
    ("scale 1.5 .5", {"color": "1 1 0", "scale": "1.5 0.5 1"}),
    ("brightness 2", {"color": "0.4 0.4 0.4", "brightness": 2.0}),
    ("tint effect", {"color": "1 1 1", "effects": [{"file": "effects/tint/effect.json", "id": 900, "name": "tint", "visible": True,
                                                    "passes": [{"id": 901, "constantshadervalues": {"color": "0 1 0", "alpha": 1.0}}]}]}),
    ("hidden", {"color": "1 0 0", "visible": False}),
    ("white alpha 1", {"color": "1 1 1"}),
]


def centre(i):
    return 190 + (i % COLS) * 385, 900 - (i // COLS) * 240


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "solid layers", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = [{"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True}]
    for i, (label, keys) in enumerate(CELLS):
        x, y = centre(i)
        objects.append(dict({"id": 100 + i, "name": "s%d" % i, "image": SOLID, "origin": "%d %d 0" % (x, y), "size": "300 180", "visible": True}, **keys))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(win_path, ours_path):
    win = np.asarray(Image.open(win_path).convert('RGB')).astype(float)
    ours = np.asarray(Image.open(ours_path).convert('RGB').crop((0, 0, win.shape[1], win.shape[0]))).astype(float)
    height, width = win.shape[:2]
    scale = height / 1080.0
    for i, (label, _) in enumerate(CELLS):
        x, y = centre(i)
        x0, x1 = int((x - 90 - 960) * scale + width / 2), int((x + 90 - 960) * scale + width / 2)
        y0, y1 = int((1080 - y - 70) * scale), int((1080 - y + 70) * scale)
        if y1 > height - 50 or x0 < 0 or x1 > width - 14:
            print('%-16s outside the visible client' % label)
            continue
        d = np.abs(win[y0:y1, x0:x1] - ours[y0:y1, x0:x1])
        print('%-16s mean diff %6.2f  win %s  ours %s' % (label, d.mean(), win[y0:y1, x0:x1].mean((0, 1)).round(0), ours[y0:y1, x0:x1].mean((0, 1)).round(0)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

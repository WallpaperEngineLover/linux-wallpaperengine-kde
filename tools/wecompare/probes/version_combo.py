#!/usr/bin/env python3
"""genericimage2 with and without the `version` combo: where the object's alpha, brightness and color go, in live WE and in this engine.

    version_combo.py make <outdir>
    version_combo.py read <we frame> <ours png>

Cases starting with `gi` use the older `genericimage` shader (always `Bright` and `Alpha` material constants). Without `version` the shader reads the material constants `Brightness` and `Alpha` (`g_Brightness`, `g_UserAlpha`) and no `g_Color4`; with
`version` 2 it multiplies by `g_Color4` (the object's color and alpha). Editor output always has `"version": 2`, so only hand written
materials take the old branch. One tile per case over a picture, the tile's mean color printed for both engines.
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
COLS = 5
CASES = [
    ('v2 plain', {"version": 2}, {}, {}),
    ('v2 object alpha .5', {"version": 2}, {}, {"alpha": 0.5}),
    ('v2 object brightness .5', {"version": 2}, {}, {"brightness": 0.5}),
    ('v2 object color red', {"version": 2}, {}, {"color": "1 0 0"}),
    ('old plain', {}, {}, {}),
    ('old object alpha .5', {}, {}, {"alpha": 0.5}),
    ('old object brightness .5', {}, {}, {"brightness": 0.5}),
    ('old object color red', {}, {}, {"color": "1 0 0"}),
    ('old material alpha .5', {}, {"alpha": 0.5}, {}),
    ('old material brightness .5', {}, {"brightness": 0.5}, {}),
    ('old material alpha .5, object alpha .5', {}, {"alpha": 0.5}, {"alpha": 0.5}),
    ('v2 material alpha .5', {"version": 2}, {"alpha": 0.5}, {}),
    ('old material Alpha .5 (capital)', {}, {"Alpha": 0.5}, {}),
    ('old material Brightness .5 (capital)', {}, {"Brightness": 0.5}, {}),
    ('old material g_UserAlpha .5', {}, {"g_UserAlpha": 0.5}, {}),
    ('old material alpha .5, object alpha 1 explicit', {}, {"alpha": 0.5}, {"alpha": 1.0}),
    ('gi plain', {}, {}, {}),
    ('gi object alpha .5', {}, {}, {"alpha": 0.5}),
    ('gi object brightness .5', {}, {}, {"brightness": 0.5}),
    ('gi material Alpha .5', {}, {"Alpha": 0.5}, {}),
]


def centre(i):
    return 190 + (i % COLS) * 385, 900 - (i // COLS) * 240


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "version combo", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    os.makedirs(out + '/models', exist_ok=True)
    os.makedirs(out + '/materials', exist_ok=True)
    objects = [{"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True}]
    for i, (label, combos, constants, keys) in enumerate(CASES):
        json.dump({"autosize": False, "material": "materials/c%d.json" % i}, open(out + '/models/c%d.json' % i, 'w'))
        json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                               "shader": "genericimage" if label.startswith("gi ") else "genericimage2", "combos": combos, "constantshadervalues": constants, "textures": ["util/white"]}]},
                  open(out + '/materials/c%d.json' % i, 'w'))
        x, y = centre(i)
        objects.append(dict({"id": 100 + i, "name": "c%d" % i, "image": "models/c%d.json" % i, "origin": "%d %d 0" % (x, y), "size": "340 200",
                             "color": "0.9 0.9 0.9", "visible": True}, **keys))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, (label, _, _, _) in enumerate(CASES):
        x, y = centre(i)
        x0, x1, y0, y1 = int((x - 100) * kx), int((x + 100) * kx), int((1080 - y - 60) * ky), int((1080 - y + 60) * ky)
        d = np.abs(a[y0:y1, x0:x1] - b[y0:y1, x0:x1])
        print('%-40s mean diff %6.2f  WE %s  ours %s' % (label, d.mean(), a[y0:y1, x0:x1].mean((0, 1)).round(0), b[y0:y1, x0:x1].mean((0, 1)).round(0)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

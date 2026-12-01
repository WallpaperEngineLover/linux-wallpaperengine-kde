#!/usr/bin/env python3
"""The 4 pass `blur` effect set up like a real scene (pass ids, the combine pass's mask texture) with non default scale and
composite constants, one tile each, in live WE and in this engine.

    blur_mask_probe.py make <outdir>
    blur_mask_probe.py read <we frame> <ours png>
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

KNIGHT = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
PUP = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/3641773698/scene.pkg'
MASK = "masks/blur_combine_mask_e7bd597c"
VARIANTS = [
    ("default", {}, {}),
    ("scale 3", {"scale": "3 3"}, {}),
    ("scale 1 4", {"scale": "1 4"}, {}),
    ("color", {}, {"compositecolor": "1 0.4 0.4"}),
    ("alpha .5", {}, {"compositealpha": 0.5}),
    ("offset", {}, {"compositeoffset": "0.05 0.03"}),
    ("all", {"scale": "2 2"}, {"compositecolor": "0.5 1 1", "compositealpha": 1.3}),
]
COLS = 4


def centre(i):
    return 240 + (i % COLS) * 480, 880 - (i // COLS) * 300


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    unpack = here + '/../../unpack_pkg.py'
    subprocess.run([sys.executable, unpack, KNIGHT, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True, stdout=subprocess.DEVNULL)
    subprocess.run([sys.executable, unpack, PUP, out, 'blur_combine_mask', 'effects/blur', 'materials/effects/blur', 'shaders/effects/blur'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "blur mask", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, (label, scale, composite) in enumerate(VARIANTS):
        x, y = centre(i)
        passes = [{"id": 800 + i * 10}, {"constantshadervalues": dict(scale) or {"scale": "1 1"}, "id": 801 + i * 10},
                  {"combos": {"VERTICAL": 1}, "constantshadervalues": dict(scale) or {"scale": "1 1"}, "id": 802 + i * 10},
                  {"constantshadervalues": dict({"compositecolor": "1 1 1"}, **composite), "id": 803 + i * 10, "textures": [None, MASK, None]}]
        objects.append({"id": 100 + i, "name": "b%d" % i, "image": "models/centurion 1080p.json", "origin": "%d %d 0" % (x, y), "size": "440 260",
                        "visible": True, "effects": [{"file": "effects/blur/effect.json", "id": 500 + i, "name": "blur", "visible": True, "passes": passes}]})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, (label, _, _) in enumerate(VARIANTS):
        x, y = centre(i)
        box = (int((x - 220) * kx), int((1080 - y - 130) * ky), int((x + 220) * kx), int((1080 - y + 130) * ky))
        d = np.abs(a[box[1]:box[3], box[0]:box[2]] - b[box[1]:box[3], box[0]:box[2]])
        print('%d %-10s mean diff %6.2f  big %.4f' % (i, label, d.mean(), (d.max(2) > 30).mean()))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

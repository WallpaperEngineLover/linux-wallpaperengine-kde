#!/usr/bin/env python3
"""Image layers with transforms (rotation about every axis, mirrored and uneven scale, alignment pivots, the `perspective`
flag, alpha, colour, brightness, size) in live WE and in this engine: one tile each, the same picture on every tile.

    image_transforms.py make <outdir>
    image_transforms.py read <we frame> <ours png> [--write <dir>]
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
CELLS = [
    ("base", {}),
    ("angles z 20", {"angles": "0 0 20"}),
    ("angles x 40", {"angles": "40 0 0"}),
    ("angles y 40", {"angles": "0 40 0"}),
    ("scale .6 1.2", {"scale": "0.6 1.2 1"}),
    ("scale -1 1", {"scale": "-1 1 1"}),
    ("scale 1 -1", {"scale": "1 -1 1"}),
    ("topleft z 20", {"alignment": "topleft", "angles": "0 0 20"}),
    ("bottomright z 20", {"alignment": "bottomright", "angles": "0 0 20"}),
    ("left scale 1.5", {"alignment": "left", "scale": "1.5 1.5 1"}),
    ("persp x 40", {"perspective": True, "angles": "40 0 0"}),
    ("persp y 40", {"perspective": True, "angles": "0 40 0"}),
    ("persp z 200", {"perspective": True, "origin_z": 200}),
    ("alpha .5", {"alpha": 0.5}),
    ("color", {"color": "1 0.5 0.2"}),
    ("brightness 2", {"brightness": 2.0}),
    ("size 120 220", {"size": "120 220"}),
    ("angles xyz", {"angles": "20 30 40"}),
    ("persp xyz", {"perspective": True, "angles": "20 30 40"}),
    ("scale 0 1", {"scale": "0 1 1"}),
]
COLS = 5


def centre(i):
    return 190 + (i % COLS) * 385, 900 - (i // COLS) * 230


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "image transforms", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, (label, extra) in enumerate(CELLS):
        x, y = centre(i)
        extra = dict(extra)
        z = extra.pop('origin_z', 0)
        obj = {"id": 10 + i, "name": "c%d" % i, "image": "models/centurion 1080p.json", "origin": "%d %d %d" % (x, y, z), "size": "300 160",
               "alpha": 1.0, "color": "1 1 1", "visible": True}
        obj.update(extra)
        objects.append(obj)
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path, write=None):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, (label, _) in enumerate(CELLS):
        x, y = centre(i)
        box = (max(0, int((x - 190) * kx)), max(0, int((1080 - y - 110) * ky)), int((x + 190) * kx), int((1080 - y + 110) * ky))
        d = np.abs(a[box[1]:box[3], box[0]:box[2]] - b[box[1]:box[3], box[0]:box[2]])
        print('%2d %-16s mean diff %6.2f  big %.4f' % (i, label, d.mean(), (d.max(2) > 40).mean()))
        if write and d.mean() > 0.3:
            w, h = box[2] - box[0], box[3] - box[1]
            im = Image.new('RGB', (w * 2 + 4, h), (90, 0, 0))
            im.paste(we.crop(box), (0, 0))
            im.paste(ours.crop(box), (w + 4, 0))
            im.save('%s/cell_%02d.png' % (write, i))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3], sys.argv[sys.argv.index('--write') + 1] if '--write' in sys.argv else None)
    else:
        sys.exit(__doc__)

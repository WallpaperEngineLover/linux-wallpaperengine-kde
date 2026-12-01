#!/usr/bin/env python3
"""Solid layers declared with size 0 0 (3410838638's "Player Options"): does live WE draw them at the canvas size times their scale, or not
at all? The engine takes the canvas size (upstream's rule, never checked against WE).

    solid_zero_size.py make <outdir>
    solid_zero_size.py read <png>        prints the colour at the centre of each marker

Scene 1920x1080: a green layer with size 0 0 and scale 0.25 (480x270 if the canvas size is used), a blue one with size 0 0 and scale 0.1
(192x108), a red control of 200x200, a green one with width 0 and height 100 and a yellow one without a size key. The markers sit at the sides: the Windows VM can show a
grey "Wallpaper UI" window over the middle of the client.
Result 2026-11-18 (Windows VM, live WE 2.8.42): only the control is drawn, a solid layer with a zero size axis draws nothing.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

SOLID = "models/util/solidlayer.json"
CELLS = [
    ("green zero size, scale .25", (300, 540), {"size": "0 0", "scale": "0.25 0.25 1", "color": "0 1 0"}),
    ("blue zero size, scale .1", (1650, 540), {"size": "0 0", "scale": "0.1 0.1 1", "color": "0 0 1"}),
    ("red control 200x200", (1650, 900), {"size": "200 200", "color": "1 0 0"}),
    ("green zero width only", (300, 180), {"size": "0 100", "color": "0 1 0"}),
    ("yellow no size key, scale .1", (1500, 180), {"scale": "0.1 0.1 1", "color": "1 1 0"}),
]


def make(out):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "solid zero size", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, (_, (x, y), keys) in enumerate(CELLS):
        objects.append(dict({"id": 100 + i, "name": "s%d" % i, "image": SOLID, "origin": "%d %d 0" % (x, y), "visible": True}, **keys))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(path):
    img = np.asarray(Image.open(path).convert('RGB'))
    h, w = img.shape[:2]
    for label, (x, y), _ in CELLS:
        px = img[int((1080 - y) / 1080 * h), int(x / 1920 * w)]
        print('%-30s %s' % (label, tuple(int(v) for v in px)))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 3 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        sys.exit(__doc__)

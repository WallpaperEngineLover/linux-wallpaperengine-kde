#!/usr/bin/env python3
"""How a camera layer's `origin` moves the view in live WE and in this engine (the 2.8.42 editor writes the middle of the
scene, 256 256 500 for a 512 x 512 one; this engine reads the origin as an offset from the middle).

    camera_origin.py make <outdir>      writes one scene per case under <outdir>/<case> (640 x 360, a red square in the middle)
    camera_origin.py read <png> [--we]  prints where the square is, as fractions of the picture (x from the left, y from the top)

Cases: mid (320 180 500, the middle), zero (0 0 500), right (520 180 500, 200 units right of the middle), left (120 180 500),
none (no camera layer). A visible camera layer without a path shows the scene from its origin.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

W, H = 640, 360
CASES = {'none': None, 'mid': (320, 180, 500), 'zero': (0, 0, 500), 'right': (520, 180, 500), 'left': (120, 180, 500)}


def make(out):
    for case, origin in CASES.items():
        d = os.path.join(out, case)
        os.makedirs(d + '/models', exist_ok=True)
        json.dump({"file": "scene.json", "type": "scene", "title": "camera origin " + case, "general": {"properties": {}}},
                  open(d + '/project.json', 'w'))
        objects = [{"id": 1, "name": "back", "image": "models/util/solidlayer.json", "size": "%d %d" % (W, H),
                    "origin": "%d %d 0" % (W // 2, H // 2), "color": "0.1 0.1 0.1", "alpha": 1.0, "visible": True},
                   {"id": 2, "name": "square", "image": "models/util/solidlayer.json", "size": "60 60",
                    "origin": "%d %d 0" % (W // 2, H // 2), "color": "1 0 0", "alpha": 1.0, "visible": True}]
        if origin is not None:
            objects.append({"id": 3, "name": "cam", "camera": "default", "origin": "%d %d %d" % origin, "zoom": 1.0, "fov": 50.0,
                            "queuemode": "random", "solid": True, "disablepropagation": False, "visible": True})
        json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                   "general": {"orthogonalprojection": {"width": W, "height": H}, "clearcolor": "0 0 0", "bloom": False,
                               "cameraparallax": False, "camerashake": False},
                   "objects": objects}, open(d + '/scene.json', 'w'), indent=1)


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    a = np.asarray(image).astype(int)
    mask = (a[..., 0] > 150) & (a[..., 1] < 90) & (a[..., 2] < 90)
    if not mask.any():
        print('square not visible')
        return
    ys, xs = np.nonzero(mask)
    print('square at x %.3f y %.3f  (%d pixels)' % (xs.mean() / a.shape[1], ys.mean() / a.shape[0], mask.sum()))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        print(__doc__)

#!/usr/bin/env python3
"""Where a particle control point that follows the cursor (flags 1) sits in a 3D scene: one still particle emitted at it, camera at
0 0 10, far plane 20. With the rig's pointer slightly above the middle the far plane point with z 0 (WE 2.9, reversed depth) is
about 0.33 above the middle of the z 0 plane, the near plane point (2.8) on the middle. A white mark is at 0 0 0.

    cursor_point_3d.py make <outdir>
    cursor_point_3d.py read <png> [--we]      centre of the red square, pixels from the white mark
"""
import json
import os
import sys

import numpy as np
from PIL import Image


def make(out):
    for sub in ('materials', 'particles'):
        os.makedirs(out + '/' + sub, exist_ok=True)
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["util/white"]}]}, open(out + '/materials/dot.json', 'w'))
    objects = []
    for i, (color, size, flags) in enumerate((("255 255 255", 0.06, 0), ("255 20 20", 0.2, 1))):
        fixed = lambda name, value: {"name": name, "min": value, "max": value}
        json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": 10, "controlpoint": 1, "distancemax": "0 0 0", "distancemin": "0 0 0"}],
                   "controlpoint": [{"id": 0, "flags": 0, "offset": "0 0 0"}, {"id": 1, "flags": flags, "offset": "0 0 0"}],
                   "initializer": [fixed("lifetimerandom", 0.3), fixed("sizerandom", size), fixed("colorrandom", color)], "operator": [],
                   "renderer": [{"name": "sprite"}], "material": "materials/dot.json", "maxcount": 10, "flags": 0, "starttime": 0},
                  open(out + '/particles/p%d.json' % i, 'w'))
        objects.append({"id": 10 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": "0 0 0", "visible": True})
    json.dump({"file": "scene.json", "type": "scene", "title": "cursor point", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"version": 5, "camera": {"center": "0 0 0", "eye": "0 0 10", "up": "0 1 0"},
               "general": {"orthogonalprojection": None, "fov": 50.0, "nearz": 0.1, "farz": 20.0, "clearcolor": "0 0 0", "bloom": False,
                           "camerafade": False, "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(path, we):
    image = Image.open(path).convert('RGB')
    a = np.asarray(image.crop((4, 30, 1924, 1088)) if we else image.resize((1920, 1058))).astype(int)
    red = np.argwhere((a[..., 0] > 150) & (a[..., 1] < 80))
    white = np.argwhere(a.min(-1) > 200)
    print('red', red.mean(0).round(1)[::-1].tolist() if len(red) else 'not seen', 'size', int(np.ptp(red[:, 1])) + 1 if len(red) else 0,
          'white', white.mean(0).round(1)[::-1].tolist() if len(white) else 'covered')


if __name__ == '__main__':
    if sys.argv[1:2] == ['make']:
        make(sys.argv[2])
    elif sys.argv[1:2] == ['read']:
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

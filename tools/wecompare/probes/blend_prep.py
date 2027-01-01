#!/usr/bin/env python3
"""Every material "blending" value on the stock shaders that prepare their colour for it (NATIVEBLENDPREP): one big still
particle per mode (genericparticle, halo texture, so the alpha runs from 1 to 0) over a striped picture.

    blend_prep.py make <outdir>
    blend_prep.py read <we frame> <ours png>      mean difference per mode
"""
import json
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from material_blending import MODES, centre  # noqa: E402
from quick_effects import tex_bytes  # noqa: E402


def make(out):
    for sub in ('materials', 'models', 'particles'):
        os.makedirs(out + '/' + sub, exist_ok=True)
    y, x = np.mgrid[0:540, 0:960]
    stripes = np.stack([60 + 140 * ((x // 24) % 2), 90 + 100 * ((y // 24) % 2), 60 + x * 0.15, np.full(x.shape, 255)], -1)
    open(out + '/materials/bg.tex', 'wb').write(tex_bytes(stripes.astype(np.float32)))
    json.dump({"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericimage2", "textures": ["bg"]}]}, open(out + '/materials/bg.json', 'w'))
    json.dump({"material": "materials/bg.json", "width": 1920, "height": 1080}, open(out + '/models/bg.json', 'w'))
    objects = [{"id": 1, "name": "bg", "image": "models/bg.json", "origin": "960 540 0", "size": "1920 1080", "visible": True}]
    for index, mode in enumerate(MODES):
        json.dump({"passes": [{"blending": mode, "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                               "shader": "genericparticle", "textures": ["particle/halo"]}]}, open(out + '/materials/%s.json' % mode, 'w'))
        fixed = lambda name, value: {"name": name, "min": value, "max": value}
        json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": 0, "instantaneous": 1, "distancemax": "0 0 0", "distancemin": "0 0 0"}],
                   "initializer": [fixed("lifetimerandom", 1000), fixed("sizerandom", 240), fixed("colorrandom", "217 115 51"),
                                   fixed("alpharandom", 0.9)], "operator": [{"name": "movement", "gravity": "0 0 0"}],
                   "renderer": [{"name": "sprite"}], "material": "materials/%s.json" % mode, "maxcount": 1, "flags": 0, "starttime": 0},
                  open(out + '/particles/%s.json' % mode, 'w'))
        px, py = centre(index)
        objects.append({"id": 10 + index, "name": mode, "particle": "particles/%s.json" % mode, "origin": "%d %d 0" % (px, py), "visible": True})
    json.dump({"file": "scene.json", "type": "scene", "title": "blend prep", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "camerafade": False, "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we, ours):
    a = np.asarray(Image.open(we).convert('RGB').crop((4, 30, 1924, 1088))).astype(float)
    b = np.asarray(Image.open(ours).convert('RGB').resize((1920, 1058))).astype(float)
    for index, mode in enumerate(MODES):
        x, y = centre(index)
        top = int(1058 - (y + 115) * 1058 / 1080)
        box = (slice(top, top + 225), slice(x - 115, x + 115))
        print('%-18s %.2f' % (mode, np.abs(a[box] - b[box]).mean()))


if __name__ == '__main__':
    if sys.argv[1:2] == ['make']:
        make(sys.argv[2])
    elif sys.argv[1:2] == ['read']:
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

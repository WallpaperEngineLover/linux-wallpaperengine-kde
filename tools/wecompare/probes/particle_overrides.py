#!/usr/bin/env python3
"""WE 2.9 instance overrides on still particles: `disabledinstanceoverrides` of single initializers / operators (size 1, lifetime 2, color 4,
speed 8) and the hue of a nearly grey color under a color override (wallpaper64 2.9.72 `sub_1401E7760`: below 0.01 saturation
the override's hue, else moved by its distance to the reference).

    particle_overrides.py make <outdir>
    particle_overrides.py read <we frame> <ours png>      size and colour per cell
"""
import json
import os
import sys

import numpy as np
from PIL import Image

SIZE = {"name": "sizerandom", "min": 60, "max": 60}
LIFE = {"name": "lifetimerandom", "min": 500, "max": 500}
COLOR = {"name": "colorrandom", "min": "255 140 60", "max": "255 140 60"}
# exponent 1000: every particle takes the min color, the reference is the mean of min and max
GREY = {"name": "colorrandom", "min": "200 200 200", "max": "255 120 0", "exponent": 1000}
NEAR = {"name": "colorrandom", "min": "200 199 198.5", "max": "255 120 0", "exponent": 1000}
TINTED = {"name": "colorrandom", "min": "200 180 190", "max": "255 120 0", "exponent": 1000}
GROW = {"name": "sizechange", "starttime": 0, "endtime": 0.0001, "startvalue": 1.5, "endvalue": 1.5}
off = lambda entry, bits: dict(entry, disabledinstanceoverrides=bits)
BIG, BLUE = {"size": 1.8}, {"colorn": "0.2 0.4 1"}
CELLS = [
    ("plain", [SIZE, LIFE, COLOR], [], BIG), ("size off", [off(SIZE, 1), LIFE, COLOR], [], BIG),
    ("grow", [SIZE, LIFE, COLOR], [GROW], BIG), ("grow off", [SIZE, LIFE, COLOR], [off(GROW, 1)], BIG),
    ("both off", [off(SIZE, 1), LIFE, COLOR], [off(GROW, 1)], BIG), ("color", [SIZE, LIFE, COLOR], [], BLUE),
    ("color off", [SIZE, LIFE, off(COLOR, 4)], [], BLUE), ("other bits", [off(SIZE, 14), LIFE, off(COLOR, 11)], [], dict(BIG, **BLUE)),
    ("grey", [SIZE, LIFE, GREY], [], BLUE), ("near grey", [SIZE, LIFE, NEAR], [], BLUE), ("tinted", [SIZE, LIFE, TINTED], [], BLUE),
]


def spot(i):
    # clear of the middle, where WE's UI window may leave a black box
    return 170 + (i % 4) * 500 - (i % 4 >= 2) * 60, 940 if i < 4 else 160 if i < 8 else 720 - (i - 8) * 190


def make(out):
    for sub in ('materials', 'particles'):
        os.makedirs(out + '/' + sub, exist_ok=True)
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["util/white"]}]}, open(out + '/materials/dot.json', 'w'))
    objects = []
    for i, (label, initializers, operators, override) in enumerate(CELLS):
        json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": 0, "instantaneous": 1, "distancemax": "0 0 0", "distancemin": "0 0 0"}],
                   "initializer": initializers, "operator": operators, "renderer": [{"name": "sprite"}], "material": "materials/dot.json",
                   "maxcount": 1, "flags": 0, "starttime": 0}, open(out + '/particles/c%d.json' % i, 'w'))
        x, y = spot(i)
        objects.append({"id": 10 + i, "name": label, "particle": "particles/c%d.json" % i, "origin": "%d %d 0" % (x, y), "visible": True,
                        "instanceoverride": dict(override, id=50 + i)})
    json.dump({"file": "scene.json", "type": "scene", "title": "overrides", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"version": 5, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False, "camerafade": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we, ours):
    pictures = [np.asarray(Image.open(we).convert('RGB').crop((4, 30, 1924, 1088))), np.asarray(Image.open(ours).convert('RGB').resize((1920, 1058)))]
    for i, (label, *_) in enumerate(CELLS):
        x, y = spot(i)
        row = int(1058 - y * 1058 / 1080)
        found = []
        for a in pictures:
            line = a[row, x - 148:x + 148].max(1) > 20
            found.append('%3d px %s' % (line.sum(), a[row, x].tolist()))
        print('%-11s WE %-26s ours %-26s %s' % (label, *found, '' if found[0] == found[1] else '<--'))


if __name__ == '__main__':
    if sys.argv[1:2] == ['make']:
        make(sys.argv[2])
    elif sys.argv[1:2] == ['read']:
        read(*sys.argv[2:4])
    else:
        sys.exit(__doc__)

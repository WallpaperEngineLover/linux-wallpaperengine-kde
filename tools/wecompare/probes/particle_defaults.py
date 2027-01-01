#!/usr/bin/env python3
"""What particle components take for keys their file leaves out, where a 3D scene differs from a 2D one, and the angles of a
control point.

    particle_defaults.py make <outdir> <flat | deep>
    particle_defaults.py read <flat | deep> <we frame> <ours png>

`read` prints for every cell the box around what is lit (pixels from the cell's middle) and the mean colour.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

STILL = [{"name": "movement"}]
SPOT = {"name": "boxrandom", "id": 1, "rate": 0, "instantaneous": 1, "distancemin": "0 0 0", "distancemax": "0 0 0"}
BURST = {"id": 1, "rate": 0, "instantaneous": 60}
TURNED = [{"id": 0, "offset": "0 0 0", "flags": 0}, {"id": 1, "offset": "0 0 0", "angles": "0 0 1.5707963", "flags": 0}]
SIDES = {"name": "boxrandom", "distancemin": "120 0 0", "distancemax": "120 0 0", "directions": "1 0 0", "controlpoint": 1}

FLAT = [
    ("colour change, no end", SPOT, STILL + [{"name": "colorchange", "starttime": 0, "endtime": 0.001}], None, 60),
    ("colour change, black end", SPOT, STILL + [{"name": "colorchange", "starttime": 0, "endtime": 0.001, "endvalue": "0 0 0"}], None, 60),
    ("point turned", dict(BURST, **SIDES), STILL, TURNED, 10),
    ("point not turned", dict(BURST, **SIDES), STILL, TURNED[:1] + [dict(TURNED[1], angles="0 0 0")], 10),
    ("sphere, no distance", dict(BURST, name="sphererandom"), STILL, None, 10),
    ("box, no distance", dict(BURST, name="boxrandom"), STILL, None, 10),
]
DEEP = [
    ("sphere, no distance", dict(BURST, name="sphererandom"), STILL, None, 0.1),
    ("box, no distance", dict(BURST, name="boxrandom"), STILL, None, 0.1),
    ("box from the side, no directions", dict(BURST, name="boxrandom", distancemax="0 0 1.5"), STILL, None, 0.1),
    ("point turned", dict(BURST, **dict(SIDES, distancemin="1.2 0 0", distancemax="1.2 0 0")), STILL, TURNED, 0.1),
]


def place(kind, i):
    if kind == 'flat':
        return 320 + (i % 3) * 640, 800 - (i // 3) * 520
    return -4.5 + (i % 4) * 3, 0


def make(out, kind):
    cells = FLAT if kind == 'flat' else DEEP
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials', exist_ok=True)
    write = lambda path, data: json.dump(data, open(os.path.join(out, path), 'w'), indent=1)
    write('project.json', {"file": "scene.json", "type": "scene", "title": "particle defaults " + kind, "general": {"properties": {}}})
    write('materials/dot.json', {"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                                             "shader": "genericparticle", "textures": ["util/white"]}]})
    objects = []
    for i, (label, emitter, operators, points, size) in enumerate(cells):
        x, y = place(kind, i)
        system = {"emitter": [emitter], "operator": operators, "renderer": [{"name": "sprite"}], "material": "materials/dot.json", "maxcount": 200,
                  "flags": 0, "starttime": 0,
                  "initializer": [{"name": "lifetimerandom", "min": 1000, "max": 1000}, {"name": "sizerandom", "min": size, "max": size}]}
        if points:
            system["controlpoint"] = points
        write('particles/p%d.json' % i, system)
        objects.append({"id": 10 + i, "name": label, "particle": "particles/p%d.json" % i, "origin": "%s %s 0" % (x, y), "visible": True,
                        "angles": "0 1.5707963 0" if 'side' in label else "0 0 0", "scale": "1 1 1"})
    general = {"orthogonalprojection": {"width": 1920, "height": 1080} if kind == 'flat' else None, "clearcolor": "0 0 0.4", "bloom": False,
               "camerafade": False, "cameraparallax": False, "fov": 50.0, "nearz": 0.1, "farz": 1000.0}
    camera = {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"} if kind == 'flat' else {"center": "0 0 0", "eye": "0 0 10", "up": "0 1 0"}
    write('scene.json', {"version": 3, "camera": camera, "general": general, "objects": objects})


def cells_of(image, kind):
    """per cell the lit box around its middle and the mean colour of what is lit"""
    height, width = image.shape[:2]
    lit = np.abs(image - np.array([0, 0, 102])).max(2) > 30
    seen = []
    for i in range(len(FLAT if kind == 'flat' else DEEP)):
        if kind == 'flat':
            x, y = place(kind, i)
            x, y, reach = round(x * width / 1920), round((1080 - y) * height / 1080), round(300 * width / 1920)
        else:
            unit = height / 2 / (10 * np.tan(np.radians(25)))
            x, y, reach = round(width / 2 + place(kind, i)[0] * unit), height // 2, round(1.49 * unit)
        top, left = max(0, y - reach), max(0, x - reach)
        rows, columns = np.nonzero(lit[top:y + reach, left:x + reach])
        if len(rows) == 0:
            seen.append(None)
            continue
        colour = image[top:y + reach, left:x + reach][lit[top:y + reach, left:x + reach]].mean(0)
        seen.append((int(columns.min()) + left - x, int(columns.max()) + left - x, int(rows.min()) + top - y, int(rows.max()) + top - y,
                     tuple(int(v) for v in colour)))
    return seen


def read(kind, we_path, ours_path):
    we = Image.open(we_path).convert('RGB').crop((4, 30, 1924, 1088))
    ours = Image.open(ours_path).convert('RGB').resize((1920, 1058))
    pairs = zip(FLAT if kind == 'flat' else DEEP, *(cells_of(np.asarray(image).astype(float), kind) for image in (we, ours)))
    for cell, theirs, own in pairs:
        print('%-34s WE %-46s ours %s' % (cell[0], theirs, own))


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 5 and sys.argv[1] == 'read':
        read(*sys.argv[2:5])
    else:
        print(__doc__)

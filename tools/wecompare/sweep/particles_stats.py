#!/usr/bin/env python3
"""Random particle emitters and initializers, compared as distributions with live WE (their draws can never match pixel for pixel).

    particles_stats.py make <outdir>
    particles_stats.py read <we frame> <ours png>
    particles_stats.py list

Every cell is a burst of 60 static particles (size 14, long life, black background) on one emitter / initializer setting. `read` finds
the particles in each cell of both frames (connected bright blobs) and prints, per cell and per measured value (x, y, red, green,
blue, brightness, area), the two-sample Kolmogorov-Smirnov statistic D of WE against ours and the ratio of the standard deviations.
With 60 particles each D above 0.30 or a deviation ratio outside 0.6 to 1.6 is flagged: that is a different distribution, not
sampling noise (a same engine against itself stays under about 0.25).
"""
import json
import os
import sys

import numpy as np
from PIL import Image

COUNT = 60
CELLS = [
    ("box 200x100", {"emitter": {"distancemax": "100 50 0", "distancemin": "-100 -50 0"}}),
    ("box min 40 max 100", {"emitter": {"distancemax": "100 50 0", "distancemin": "40 20 0"}}),
    ("box sign x", {"emitter": {"distancemax": "100 50 0", "distancemin": "0 0 0", "sign": "1 0 0"}}),
    ("box directions x", {"emitter": {"distancemax": "100 50 0", "distancemin": "0 0 0", "directions": "1 0 0"}}),
    ("sphere 80", {"emitter": {"name": "sphererandom", "distancemax": 80, "distancemin": 0}}),
    ("sphere 40 to 80", {"emitter": {"name": "sphererandom", "distancemax": 80, "distancemin": 40}}),
    ("sphere sign y", {"emitter": {"name": "sphererandom", "distancemax": 80, "distancemin": 0, "sign": "0 1 0"}}),
    ("color range", {"init": [{"name": "colorrandom", "min": "255 0 0", "max": "255 255 0"}]}),
    ("color exponent 3", {"init": [{"name": "colorrandom", "min": "0 0 0", "max": "255 255 255", "exponent": 3.0}]}),
    ("hsv color", {"init": [{"name": "hsvcolorrandom", "huemin": 0.0, "huemax": 1.0, "huesteps": 6, "saturationmin": 0.5, "saturationmax": 1.0,
                              "valuemin": 0.5, "valuemax": 1.0}]}),
    ("hsv color 3 steps", {"init": [{"name": "hsvcolorrandom", "huemin": 0.1, "huemax": 0.6, "huesteps": 3, "saturationmin": 1.0,
                                       "saturationmax": 1.0, "valuemin": 1.0, "valuemax": 1.0}]}),
    ("color list", {"init": [{"name": "colorlist", "colors": ["255 0 0", "0 255 0", "0 0 255"]}]}),
    ("alpha range", {"init": [{"name": "alpharandom", "min": 0.2, "max": 0.8}]}),
    ("alpha exponent 3", {"init": [{"name": "alpharandom", "min": 0.0, "max": 1.0, "exponent": 3.0}]}),
    ("size range", {"init": [{"name": "sizerandom", "min": 8, "max": 30}]}),
    ("size exponent 3", {"init": [{"name": "sizerandom", "min": 8, "max": 30, "exponent": 3.0}]}),
    ("position offset", {"init": [{"name": "positionoffsetrandom", "distance": 60.0, "scale": 1.0}]}),
    ("position offset x", {"init": [{"name": "positionoffsetrandom", "distance": 60.0, "scale": 1.0, "directions": "1 0 0"}]}),
    ("sphere cone .25", {"emitter": {"name": "sphererandom", "distancemax": 80, "distancemin": 0, "cone": 0.25}}),
    ("sphere cone .5 shell", {"emitter": {"name": "sphererandom", "distancemax": 80, "distancemin": 40, "cone": 0.5}}),
]
MOVE = [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}]
# STATS_SET=motion: WE's first frame is taken long after the burst, so the particles must stop on their own: drag 1.5 leaves each one
# at its start plus speed / 1.5, reached well before either engine's frame
SETTLE = [{"name": "movement", "drag": 1.5, "gravity": "0 0 0"}]
SMALL_BOX = {"distancemax": "60 30 0", "distancemin": "-60 -30 0"}
# the angle is simplex noise of (phase + the renderer's scene clock) * timescale, and the engines' clocks at the burst differ: timescale 0
# pins the noise at 0, leaving offset as the angle about `right` and `forward` as the direction
TURBULENT = lambda **kw: {"name": "turbulentvelocityrandom", "speedmin": 150.0, "speedmax": 150.0, "timescale": 0.0, **kw}
CELLS_MOTION = [
    ("turbulent default", {"emitter": SMALL_BOX, "init": [TURBULENT ()], "op": SETTLE}),
    ("turbulent fwd x", {"emitter": SMALL_BOX, "init": [TURBULENT (forward = "1 0 0")], "op": SETTLE}),
    ("turbulent fwd -y", {"emitter": SMALL_BOX, "init": [TURBULENT (forward = "0 -1 0")], "op": SETTLE}),
    ("turbulent offset 1.2", {"emitter": SMALL_BOX, "init": [TURBULENT (offset = 1.2)], "op": SETTLE}),
    ("turbulent offset 1.2 right -z", {"emitter": SMALL_BOX, "init": [TURBULENT (offset = 1.2, right = "0 0 -1")], "op": SETTLE}),
    ("turbulent right y offset 1", {"emitter": SMALL_BOX, "init": [TURBULENT (forward = "1 0 0", right = "0 1 0", offset = 1.0)], "op": SETTLE}),
    ("velocity random x", {"emitter": SMALL_BOX, "init": [{"name": "velocityrandom", "min": "60 -20 0", "max": "180 20 0"}], "op": SETTLE}),
]
if os.environ.get('STATS_SET') == 'motion':
    CELLS = CELLS_MOTION
COLS = 5


def centre(i):
    return 190 + (i % COLS) * 385, 880 - (i // COLS) * 280


def make(out):
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "particle stats", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, (label, spec) in enumerate(CELLS):
        json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                               "shader": "genericparticle", "textures": ["particle/halo"]}]}, open(out + '/materials/particle/m%d.json' % i, 'w'))
        emitter = {"name": "boxrandom", "id": 1, "rate": 0, "instantaneous": COUNT, "distancemax": "100 50 0", "distancemin": "-100 -50 0", "origin": "0 0 0"}
        emitter.update(spec.get("emitter", {}))
        init = [{"name": "lifetimerandom", "min": 100000, "max": 100000}, {"name": "sizerandom", "min": 14, "max": 14}]
        for item in spec.get("init", []):
            init = [x for x in init if x["name"] != item["name"]] + [item]
        json.dump({"emitter": [emitter], "initializer": init, "operator": spec.get("op", []), "renderer": [{"name": "sprite"}],
                   "material": "materials/particle/m%d.json" % i, "maxcount": COUNT, "flags": 0, "starttime": 0},
                  open(out + '/particles/p%d.json' % i, 'w'), indent=1)
        x, y = centre(i)
        objects.append({"id": 20 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": "%d %d 0" % (x, y), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def blobs(cell):
    import cv2
    grey = cell.astype(np.float32).max(2)
    mask = (grey > 40).astype(np.uint8)
    count, labels, stats, centroids = cv2.connectedComponentsWithStats(mask)
    rows = []
    for k in range(1, count):
        area = stats[k, cv2.CC_STAT_AREA]
        if area < 6:
            continue
        cx, cy = centroids[k]
        peak = cell[labels == k].astype(float)
        brightest = peak[peak.max(1).argmax()]
        rows.append((cx, cy, brightest[0], brightest[1], brightest[2], brightest.max(), area))
    return np.array(rows)


def ks(a, b):
    values = np.sort(np.concatenate([a, b]))
    cdf_a = np.searchsorted(np.sort(a), values, side='right') / len(a)
    cdf_b = np.searchsorted(np.sort(b), values, side='right') / len(b)
    return float(np.abs(cdf_a - cdf_b).max())


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = np.asarray(we.crop((4, 30, we.width, we.height)).resize((1916, 1050)))
    ours = np.asarray(Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050)))
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    names = ['x', 'y', 'red', 'green', 'blue', 'bright', 'area']
    for i, (label, _) in enumerate(CELLS):
        x, y = centre(i)
        box = (max(0, int((x - 190) * kx)), max(0, int((1080 - y - 140) * ky)), int((x + 190) * kx), int((1080 - y + 140) * ky))
        a, b = blobs(we[box[1]:box[3], box[0]:box[2]]), blobs(ours[box[1]:box[3], box[0]:box[2]])
        if len(a) < 10 or len(b) < 10:
            print('%2d %-20s too few blobs (WE %d, ours %d)' % (i, label, len(a), len(b)))
            continue
        flags = []
        for column, name in enumerate(names):
            d = ks(a[:, column], b[:, column])
            ratio = (a[:, column].std() + 1e-6) / (b[:, column].std() + 1e-6)
            if d > 0.30 or not 0.6 < ratio < 1.6:
                flags.append('%s D %.2f sd x%.2f' % (name, d, ratio))
        print('%2d %-20s WE %2d ours %2d  %s' % (i, label, len(a), len(b), '; '.join(flags) if flags else 'same'))


if __name__ == '__main__':
    if len(sys.argv) >= 2 and sys.argv[1] == 'list':
        for i, (label, _) in enumerate(CELLS):
            print(i, label)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

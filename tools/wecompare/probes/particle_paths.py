#!/usr/bin/env python3
"""WE 2.9 particle path components on steady streams: movementpath (every endbehavior, a path run backwards, travel
modes 0 / 1 / 2, mode 1, a closed path), forcepath, and the layerpath emitter (sequential spots, start direction
along the tangent and to its side). Each cell has its own path object (a particle object's "dependencies" entry of type
path) and particles without random parts, so the picture is the same at any time once the first ones have died.

    particle_paths.py make <outdir>
    particle_paths.py read <we frame> <ours png>

Render WE with `WE_INSTALL=we29 render_we.py` and ours with `FPS=15 render_ours.sh` (the rig's WE runs at 15 fps and
particle motion depends on the frame time). `read` prints per cell the mean distance from each picture's particle
pixels to the other's (both ways), found by the cell's colour.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

FIX = lambda name, value: {"name": name, "min": value, "max": value}
ARC = [("-150 -50 0", 0), ("0 60 0", 0), ("150 -50 0", 0)]
LOOP = [("-110 -90 0", 0), ("110 -90 0", 0), ("110 90 0", 0), ("-110 90 0", 0)]
AT_START = {"name": "layerpath", "id": 1, "rate": 15, "start": 0, "end": 0}
AT_END = {"name": "layerpath", "id": 1, "rate": 15, "start": 1, "end": 1}


def mp(**keys):
    return dict({"name": "movementpath", "speedmin": 60, "speedmax": 60}, **keys)


CELLS = [
    ("stop", "1 0.25 0.25", ARC, AT_START, [mp(endbehavior=1)], 8),
    ("die", "0.25 1 0.25", ARC, AT_START, [mp(endbehavior=4)], 12),
    ("leave + gravity", "0.35 0.5 1", ARC, AT_START, [mp(endbehavior=5, gravity="0 -80 0")], 6),
    ("loop, open path", "1 1 0.25", ARC, AT_START, [mp(endbehavior=2)], 4),
    ("ping-pong", "1 0.25 1", ARC, AT_START, [mp(endbehavior=3, speedmin=120, speedmax=120)], 4.5),
    ("backwards, leave", "0.25 1 1", ARC, AT_END, [mp(start=1, end=0, endbehavior=5)], 9),
    ("percent, leave", "1 0.6 0.15", ARC, AT_START, [mp(travelmode=1, speedmin=20, speedmax=20, endbehavior=5)], 7),
    ("over lifetime", "0.65 0.35 1", ARC, AT_START, [mp(travelmode=2, endbehavior=1)], 3),
    ("mode 1", "1 1 1", ARC, {"name": "boxrandom", "id": 1, "rate": 15, "distancemin": "0 0 0", "distancemax": "0 0 0",
                              "origin": "-150 30 0"}, [mp(mode=1, endbehavior=5)], 8),
    ("closed, default", "0.6 1 0.6", LOOP, AT_START, [mp()], 9),
    ("forcepath", "1 0.5 0.7", ARC, {"name": "boxrandom", "id": 1, "rate": 15, "distancemin": "0 0 0",
                                       "distancemax": "0 0 0", "origin": "-150 90 0"},
     [{"name": "movement"}, {"name": "forcepath", "strength": 50, "attraction": 2, "damping": 0.5}], 6),
    ("layerpath side", "0.6 0.8 1", ARC, {"name": "layerpath", "id": 1, "rate": 20, "sequential": True,
                                            "sequencecount": 5, "speedmin": 70, "speedmax": 70, "direction": "0 1 0"},
     [{"name": "movement"}], 1.5),
    ("layerpath tangent, mirror", "0.9 0.9 0.5", ARC,
     {"name": "layerpath", "id": 1, "rate": 20, "sequential": True, "sequencecount": 4, "speedmin": 70,
      "speedmax": 70, "limitbehavior": "mirror"}, [{"name": "movement"}], 1.5),
    ("tangent at 0", "0.3 0.9 0.6", ARC, {"name": "layerpath", "id": 1, "rate": 20, "start": 0, "end": 0, "speedmin": 70,
                                          "speedmax": 70}, [{"name": "movement"}], 1.5),
    ("tangent at 1", "0.9 0.4 0.2", ARC, {"name": "layerpath", "id": 1, "rate": 20, "start": 1, "end": 1, "speedmin": 70,
                                          "speedmax": 70}, [{"name": "movement"}], 1.5),
]


def centre(i):
    return 192 + (i % 5) * 384, 900 - (i // 5) * 360


def make(out):
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "particle paths", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["particle/halo"]}]},
              open(out + '/materials/particle/dot.json', 'w'))
    objects = []
    for i, (label, color, points, emitter, ops, life) in enumerate(CELLS):
        x, y = centre(i)
        path_id, system_id = 100 + i, 200 + i
        objects.append({"id": path_id, "name": "path%d" % i, "origin": "%d %d 0" % (x, y), "visible": True,
                        "path": {"closed": points is LOOP,
                                 "points": [{"id": k + 1, "position": p, "mode": m} for k, (p, m) in enumerate(points)]}})
        rgb = " ".join(str(round(float(c) * 255)) for c in color.split())
        json.dump({"emitter": [emitter],
                   "initializer": [FIX("lifetimerandom", life), FIX("sizerandom", 12), FIX("colorrandom", rgb)],
                   "operator": ops, "renderer": [{"name": "sprite"}], "material": "materials/particle/dot.json",
                   "maxcount": 1000, "flags": 0, "starttime": 0},
                  open(out + '/particles/p%d.json' % i, 'w'), indent=1)
        objects.append({"id": system_id, "name": "p%d" % i, "particle": "particles/p%d.json" % i,
                        "origin": "%d %d 0" % (x, y), "scale": "1 1 1", "angles": "0 0 0", "visible": True,
                        "dependencies": [{"id": path_id, "index": 0, "type": "path"}]})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def mask(a, color):
    rgb = np.array([float(c) for c in color.split()])
    target = rgb / rgb.max()
    lum = a.max(axis=2)
    norm = a / np.maximum(lum[..., None], 1e-3)
    return (lum > 0.25) & (np.abs(norm - target).max(axis=2) < 0.12)


def one_way(src, dst):
    if len(src) == 0 or len(dst) == 0:
        return float('nan')
    best = np.full(len(src), np.inf)
    for start in range(0, len(dst), 2000):
        chunk = dst[start:start + 2000]
        d = ((src[:, None, :] - chunk[None, :, :]) ** 2).sum(axis=2)
        best = np.minimum(best, d.min(axis=1))
    return float(np.sqrt(best).mean())


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB').crop((4, 30, 1924, 1088))
    ours = Image.open(ours_path).convert('RGB').resize((1920, 1058))
    a, b = np.asarray(we).astype(float) / 255, np.asarray(ours).astype(float) / 255
    for i, (label, color, _, _, _, _) in enumerate(CELLS):
        x, y = centre(i)
        box = (slice(max(0, 1058 - y - 180), 1058 - y + 180), slice(max(0, x - 192), x + 192))
        pw = np.argwhere(mask(a[box], color))[::3].astype(float)
        po = np.argwhere(mask(b[box], color))[::3].astype(float)
        print('%-26s WE px %5d ours px %5d   WE->ours %5.1f  ours->WE %5.1f' % (label, len(pw) * 3, len(po) * 3,
                                                                              one_way(pw, po), one_way(po, pw)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)

#!/usr/bin/env python3
"""WE 2.9 particle operator keys on steady streams: movement `gravityspeedlimit` and flag 2 (resting particles get no
gravity), oscillateposition `onlywhenmoving`, the remap input `distancetocamera`, controlpointattract flag 4 (pull towards the ray through the cursor, with
`lift` and `maxdownwardspeed`) and a controlpointattract blend window. Every cell is one emitter at a fixed point with a
fixed start velocity and colour, so each particle takes the same path and the stream draws it; the picture is the same at
any time once the first particles have died.

    particle_29.py make <outdir>
    particle_29.py read <we frame> <ours png>

Render WE with `WE_INSTALL=we29 render_we.py` (its pointer rests at the window centre) and ours with `render_ours.sh`
(LWE_HEADLESS_CURSOR defaults to the same point). `read` prints, per cell, the stream's extent and its mean distance
between the two pictures (the centre line of the cell's colour, column by column or row by row).
"""
import json
import os
import sys

import numpy as np
from PIL import Image

CURSOR = (956.0, 559.4)
FIX = lambda name, value: {"name": name, "min": value, "max": value}
CELLS = [
    ("limit", (160, 1000), "1 0.2 0.2", "80 0 0", [{"name": "movement", "gravity": "0 -600 0", "gravityspeedlimit": 150}]),
    ("no limit", (420, 1000), "0.2 1 0.2", "80 0 0", [{"name": "movement", "gravity": "0 -600 0"}]),
    ("flag 2 rest", (680, 1000), "0.3 0.5 1", "0 0 0", [{"name": "movement", "gravity": "0 -600 0", "flags": 2}]),
    ("flag 2 moving", (940, 1000), "1 1 0.2", "80 0 0", [{"name": "movement", "gravity": "0 -600 0", "flags": 2}]),
    ("limit + flag 2", (1200, 1000), "1 0.2 1", "0 0 0", [{"name": "movement", "gravity": "0 -600 0", "flags": 2,
                                                         "gravityspeedlimit": 100}]),
    ("still, onlywhenmoving", (1500, 1000), "0.2 1 1", "0 0 0",
     [{"name": "oscillateposition", "frequencymin": 1, "frequencymax": 1, "scalemin": 60, "scalemax": 60, "phasemin": 0,
       "phasemax": 0, "mask": "1 0 0", "onlywhenmoving": True}]),
    ("moving, onlywhenmoving", (1750, 1000), "1 0.6 0.1", "0 -120 0",
     [{"name": "movement", "gravity": "0 0 0"},
      {"name": "oscillateposition", "frequencymin": 1, "frequencymax": 1, "scalemin": 60, "scalemax": 60, "phasemin": 0,
       "phasemax": 0, "mask": "1 0 0", "onlywhenmoving": True}]),
    ("cursor attract", (CURSOR[0] - 600, CURSOR[1] - 180), "0.6 0.3 1", "150 0 0",
     [{"name": "movement", "gravity": "0 0 0"},
      {"name": "controlpointattract", "flags": 4, "scale": 300, "threshold": 400}]),
    ("cursor lift", (CURSOR[0] - 380, CURSOR[1] + 250), "1 1 1", "120 0 0",
     [{"name": "movement", "gravity": "0 -150 0"},
      {"name": "controlpointattract", "flags": 4, "scale": 60, "threshold": 500, "lift": 200, "maxdownwardspeed": 60}]),
    ("attract blend", (200, 300), "1 0.5 0.7", "0 150 0",
     [{"name": "movement", "gravity": "0 0 0"},
      {"name": "controlpointattract", "controlpoint": 1, "scale": 300, "threshold": 600, "blendinstart": 0,
       "blendinend": 0.6}]),
    ("attract no blend", (1300, 300), "0.6 0.8 1", "0 150 0",
     [{"name": "movement", "gravity": "0 0 0"},
      {"name": "controlpointattract", "controlpoint": 1, "scale": 300, "threshold": 600}]),
    ("distance to camera", (60, 75), "0.5 1 0.5", "200 0 0",
     [{"name": "movement", "gravity": "0 0 0"},
      {"name": "remapvalue", "input": "distancetocamera", "output": "size", "operation": "remap", "inputrangemin": 2000,
       "inputrangemax": 2150, "outputrangemin": 5, "outputrangemax": 60}]),
]


def make(out):
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "particle 2.9", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["particle/halo"]}]},
              open(out + '/materials/particle/dot.json', 'w'))
    objects = []
    for i, (label, (x, y), color, velocity, ops) in enumerate(CELLS):
        system = {"emitter": [{"name": "boxrandom", "id": 1, "rate": 40, "distancemax": "0 0 0", "distancemin": "0 0 0",
                               "origin": "0 0 0"}],
                  "initializer": [FIX("lifetimerandom", 4.0), FIX("sizerandom", 14), FIX("colorrandom", " ".join(str(round(float(c) * 255)) for c in color.split())),
                                  FIX("velocityrandom", velocity)],
                  "operator": ops, "renderer": [{"name": "sprite"}], "material": "materials/particle/dot.json",
                  "maxcount": 400, "flags": 0, "starttime": 0}
        if label.startswith("attract"):
            system["controlpoint"] = [{"id": 0, "flags": 0, "offset": "0 0 0"}, {"id": 1, "flags": 0, "offset": "300 300 0"}]
        json.dump(system, open(out + '/particles/p%d.json' % i, 'w'), indent=1)
        objects.append({"id": 20 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i,
                        "origin": "%g %g 0" % (x, y), "scale": "1 1 1", "angles": "0 0 0", "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def stream(a, color):
    rgb = np.array([float(c) for c in color.split()])
    target = rgb / rgb.max()
    lum = a.max(axis=2)
    norm = a / np.maximum(lum[..., None], 1e-3)
    mask = (lum > 0.25) & (np.abs(norm - target).max(axis=2) < 0.2)
    return mask


def centre_line(mask):
    ys, xs = np.nonzero(mask)
    if len(xs) < 10:
        return None
    wide = xs.max() - xs.min() >= ys.max() - ys.min()
    line = {}
    for k in (np.unique(xs) if wide else np.unique(ys)):
        sel = (xs == k) if wide else (ys == k)
        line[int(k)] = float(ys[sel].mean() if wide else xs[sel].mean())
    return wide, line, (xs.min(), ys.min(), xs.max(), ys.max())


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB').crop((4, 30, 1924, 1088))
    ours = Image.open(ours_path).convert('RGB').resize((1920, 1058))
    a, b = np.asarray(we).astype(float) / 255, np.asarray(ours).astype(float) / 255
    for i, (label, _, color, _, _) in enumerate(CELLS):
        cw, co = centre_line(stream(a, color)), centre_line(stream(b, color))
        if cw is None or co is None:
            print('%-24s WE %s  ours %s' % (label, 'missing' if cw is None else cw[2], 'missing' if co is None else co[2]))
            continue
        keys = sorted(set(cw[1]) & set(co[1]))
        d = np.mean([abs(cw[1][k] - co[1][k]) for k in keys]) if keys else float('nan')
        print('%-24s WE box %-26s ours box %-26s line diff %.1f px over %d' % (label, tuple(int(v) for v in cw[2]),
                                                                             tuple(int(v) for v in co[2]), d, len(keys)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)

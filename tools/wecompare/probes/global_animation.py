#!/usr/bin/env python3
"""WE 2.9 global animations: scene.json "globalanimations" entries ({id, keyframes, options}) that a property's
"animation" links to with {"scope": "global", "globalanimation": id}.

    global_animation.py make <outdir> [--rate r] [--length frames]
    global_animation.py random <outdir>      three local clocks with "random": true, a turn of 90 degrees in 100 s
    global_animation.py read <png> [--we]

Three squares spin with an "angles" animation: A has the keyframes itself, B links to a global animation with the same
keyframes, C links to it too but also carries its own reversed keyframes. `--rate` / `--length` change only the global
entry's options (the shared clock). `read` prints each square's angle (mod 90).
"""
import json
import os
import sys

import numpy as np
from PIL import Image

SPIN = {"c0": [{"frame": 0, "value": 0}, {"frame": 60, "value": 0}],
        "c1": [{"frame": 0, "value": 0}, {"frame": 60, "value": 0}],
        "c2": [{"frame": 0, "value": 0}, {"frame": 60, "value": 6.2831853}],
        "options": {"fps": 30, "length": 60, "mode": "loop", "wraploop": False}}
REVERSED = dict(SPIN, c2=[{"frame": 0, "value": 0}, {"frame": 60, "value": -6.2831853}])
CENTERS = [(480, 540), (960, 540), (1440, 540)]


def make(out, rate=None, length=None, alone=False):
    os.makedirs(out + '/materials', exist_ok=True)
    os.makedirs(out + '/models', exist_ok=True)
    json.dump({"passes": [{"shader": "genericimage2", "textures": ["util/white"], "blending": "translucent"}]},
              open(out + '/materials/white.json', 'w'))
    json.dump({"material": "materials/white.json", "width": 200, "height": 200}, open(out + '/models/white.json', 'w'))
    animations = [SPIN, {"scope": "global", "globalanimation": 7},
                  dict(REVERSED, scope="global", globalanimation=7)]
    if alone:
        slow = json.loads(json.dumps(SPIN).replace('6.2831853', '1.5707963').replace('"frame": 60', '"frame": 3000'))
        slow["options"].update(length=3000, random=True)
        animations = [slow] * 3
    objects = []
    for i, ((x, y), animation) in enumerate(zip(CENTERS, animations)):
        objects.append({"id": 10 + i, "name": "sq%d" % i, "image": "models/white.json", "origin": "%d %d 0" % (x, y),
                        "size": "200 200", "visible": True,
                        "angles": {"value": "0 0 0", "animation": animation}})
    json.dump({"file": "scene.json", "type": "scene", "title": "global animation", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    json.dump({"version": 3, "camera": {"center": "960 540 0", "eye": "960 540 1", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "globalanimations": [global_entry(rate, length)],
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def global_entry(rate, length):
    entry = json.loads(json.dumps(SPIN))
    entry.update(id=7, name="spin")
    if rate is not None:
        entry["options"]["rate"] = rate
    if length is not None:
        entry["options"]["length"] = length
    return entry


def angle(mask):
    ys, xs = np.nonzero(mask)
    if len(xs) < 50:
        return None
    pts = np.stack([xs - xs.mean(), ys - ys.mean()])
    # the corners of a square: the farthest pixel from the centre gives the diagonal's direction
    far = np.argmax((pts ** 2).sum(0))
    return (np.degrees(np.arctan2(pts[1, far], pts[0, far])) - 45.0) % 90.0


def read(path, we):
    im = Image.open(path).convert('L')
    if we:
        im = im.crop((4, 30, 1924, 1088))
    a = np.asarray(im.resize((1920, 1080)))
    for i, (x, y) in enumerate(CENTERS):
        crop = a[y - 200:y + 200, x - 200:x + 200] > 128
        value = angle(crop)
        print('%s %s' % ('ABC'[i], 'missing' if value is None else '%.1f' % value))


if __name__ == '__main__':
    args = sys.argv
    if len(args) >= 3 and args[1] == 'make':
        make(args[2], float(args[args.index('--rate') + 1]) if '--rate' in args else None,
             int(args[args.index('--length') + 1]) if '--length' in args else None)
    elif len(args) >= 3 and args[1] == 'random':
        make(args[2], alone=True)
    elif len(args) >= 3 and args[1] == 'read':
        read(args[2], '--we' in args)
    else:
        sys.exit(__doc__)

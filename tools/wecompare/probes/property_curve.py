#!/usr/bin/env python3
"""Property animation sampling: a script steps an origin animation (bezier handles, a step key, fps 10 and 24) with setFrame through
tenths, whole frames and the end, and records the value of the next frame (see bone_physics.py for the recorder).

    property_curve.py make <outdir>
    bone_physics.py collect <outdir> <we.json> --raw
    property_curve.py compare <we.json> <ours.json | scenestorage .bin>
"""
import json
import os
import sys

from bone_ik import both_rows
from bone_physics import KEY

SCRIPT = """'use strict';
const rows = [], steps = [];
for (let i = 0; i <= 150; i++) steps.push(i * 0.1);
for (let i = 0; i <= 30; i++) steps.push(i);
steps.push(29.99, 30.5, 31, 40, -1);
let n = 0;
export function update(value) {
  const ids = [1, 2], layers = ids.map(i => thisScene.getLayerByID(String(i)));
  if (n > 0 && n <= steps.length) rows.push({ dt: engine.frametime, step: steps[n - 1], x: layers.map(l => Number(l.origin.x.toPrecision(7))) });
  if (n < steps.length) layers.forEach(l => { const a = l.getAnimation('a'); a.pause(); a.setFrame(steps[n]); });
  if (n === steps.length) localStorage.set('%s', rows);
  n++;
  return value;
}"""


def make(out):
    for sub in ('materials', 'models'):
        os.makedirs(out + '/' + sub, exist_ok=True)
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericimage2", "textures": ["util/white"]}]}, open(out + '/materials/white.json', 'w'))
    json.dump({"material": "materials/white.json", "width": 40, "height": 40}, open(out + '/models/white.json', 'w'))

    def key(frame, value, back=(-1, 0), front=(1, 0), step=False):
        handle = lambda at: {"enabled": True, "x": at[0], "y": at[1]}
        return {"frame": frame, "value": value, "back": handle(back), "front": handle(front), "lockangle": True, "locklength": True} | ({"step": True} if step else {})

    track = [key(0, 0), key(7, 300, (-0.6, -40), (0.8, 60)), key(14, 120), key(21, 500, step=True), key(30, 0, (-0.3, 90))]
    flat = [key(0, 0)]
    objects = [{"id": i, "name": "box%d" % i, "image": "models/white.json", "scale": "1 1 1", "angles": "0 0 0", "size": "40 40", "visible": True,
                "origin": {"animation": {"c0": track, "c1": flat, "c2": flat,
                                         "options": {"fps": fps, "length": 30, "mode": "loop", "name": "a", "wraploop": False}, "relative": True},
                           "value": "600 %d 0" % (200 * i)}} for i, fps in ((1, 10), (2, 24))]
    objects.append({"id": 3, "name": "runner", "image": "models/white.json", "scale": "1 1 1", "angles": "0 0 0", "size": "40 40", "visible": True,
                    "origin": "100 900 0", "alpha": {"script": SCRIPT % KEY, "value": 1.0}})
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'property curve', 'general': {'properties': {}}}, open(out + '/project.json', 'w'))
    json.dump({'version': 5, 'camera': {'center': '0 0 0', 'eye': '0 0 1', 'up': '0 1 0'},
               'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0.1 0.1 0.1', 'bloom': False, 'camerafade': False},
               'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


def compare(we, ours):
    count = 0
    rows = both_rows(we, ours)
    for a, b in zip(*rows):
        if max(abs(p - q) for p, q in zip(a['x'], b['x'])) > 0.01:
            count += 1
            if count < 25:
                print('frame %.2f  WE %s  ours %s' % (a['step'], a['x'], b['x']))
    print(count, 'of', len(rows[0]), 'steps differ')


if __name__ == '__main__':
    if sys.argv[1:2] == ['make']:
        make(sys.argv[2])
    elif sys.argv[1:2] == ['compare']:
        compare(*sys.argv[2:4])
    else:
        sys.exit(__doc__)

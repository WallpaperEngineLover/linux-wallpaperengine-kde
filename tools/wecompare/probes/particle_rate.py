#!/usr/bin/env python3
"""The instance override "rate" below 0.01: WE 2.8.42 kept it at 0.01 or more, 2.9 (wallpaper64 2.9.72 `sub_14020AA30`) does not.

    particle_rate.py make <outdir>

One row per rate. Left half: one particle emitted at once that moves right at 40 px/s. Right half: an emitter with one particle per
second, moving the same way. Rows: 1, 0.5, 0.005, 0, -0.5 and three scripts that turn 1 into 0, 0.005 and -0.5 after 3 s.
"""
import json
import os
import sys


def after(value):
    return {"value": 1.0, "script": "'use strict';\nexport function update(value) { return engine.runtime < 3 ? 1 : %s; }\n" % value}


ROWS = [1.0, 0.5, 0.005, 0.0, -0.5, after(0), after(0.005), after(-0.5)]


def make(out):
    for sub in ('materials', 'particles'):
        os.makedirs(out + '/' + sub, exist_ok=True)
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["util/white"]}]}, open(out + '/materials/dot.json', 'w'))
    still = {"name": "boxrandom", "id": 1, "distancemax": "0 0 0", "distancemin": "0 0 0"}
    for name, emitter in (('once', dict(still, rate=0, instantaneous=1)), ('stream', dict(still, rate=1))):
        json.dump({"emitter": [emitter], "initializer": [
            {"name": "sizerandom", "min": 30, "max": 30}, {"name": "lifetimerandom", "min": 500, "max": 500},
            {"name": "velocityrandom", "min": "40 0 0", "max": "40 0 0"}],
            "operator": [{"name": "movement", "gravity": "0 0 0", "drag": 0}], "renderer": [{"name": "sprite"}],
            "material": "materials/dot.json", "maxcount": 20, "flags": 0, "starttime": 0}, open(out + '/particles/%s.json' % name, 'w'))
    objects = []
    for i, rate in enumerate(ROWS):
        for k, name in enumerate(('once', 'stream')):
            objects.append({"id": 10 + 2 * i + k, "name": "%s%d" % (name, i), "particle": "particles/%s.json" % name, "visible": True,
                            "origin": "%d %d 0" % (200 + 900 * k, 1000 - 125 * i), "instanceoverride": {"id": 50 + 2 * i + k, "rate": rate}})
    json.dump({"file": "scene.json", "type": "scene", "title": "rate", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"version": 5, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False, "camerafade": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if sys.argv[1:2] != ['make'] or len(sys.argv) != 3:
        sys.exit(__doc__)
    make(sys.argv[2])

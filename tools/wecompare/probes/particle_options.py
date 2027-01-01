#!/usr/bin/env python3
"""Options of particle components that are easy to miss, as steady streams without random parts in what is seen: the layerpath
emitter's flags 0x10000 (its sequence starts over with every period) and 0x20000 (the count override scales sequencecount),
velocityrandom in the path's frame, a path in a child system and in a child the parent restarts, the same two flags (2 and 1) of
mapsequencearoundcontrolpoint, a second movement operator, turbulence and angularmovement outside of their blend window, a
box emitter's speed, the speed override on what a moving layer's particles take from its control point.

    particle_options.py make <outdir>
    particle_options.py read <we frame> <ours png>

Rendered and read like particle_paths.py.
"""
import json
import os
import sys

import particle_paths
from particle_paths import ARC, FIX, centre

LINE = [("-150 0 0", 3), ("150 0 0", 3)]
STILL = [{"name": "movement"}]
PERIODS = {"minperiodicduration": 1, "maxperiodicduration": 1, "minperiodicdelay": 1, "maxperiodicdelay": 1}
SPOTS = {"name": "layerpath", "id": 1, "rate": 20, "sequential": True}
HERE = {"name": "boxrandom", "id": 1, "rate": 8, "distancemin": "0 0 0", "distancemax": "0 0 0"}
BESIDE = dict(HERE, origin="0 60 0")
NEVER = {"blendinstart": 2, "blendinend": 3, "blendoutstart": 4, "blendoutend": 5}
SIDEWAYS = {"name": "velocityrandom", "min": "0 70 0", "max": "0 70 0"}
SWAY = "'use strict';\nlet at;\nexport function update (v) { at = at ?? v.x; v.x = at + 60 * Math.sin (engine.runtime * 3); return v; }"


def cell(label, color, points, emitter, operators, life, initializers=(), override=None, child=None, size=12, white=False, sway=False):
    return {"label": label, "color": color, "points": points, "emitter": emitter, "operators": operators, "life": life,
            "initializers": list(initializers), "override": override, "child": child, "size": size, "white": white, "sway": sway}


CELLS = [
    cell("path frame velocity", "1 0.25 0.25", ARC, dict(SPOTS, sequencecount=5), STILL, 1.5, [SIDEWAYS]),
    cell("count override", "0.25 1 0.25", LINE, dict(SPOTS, sequencecount=8, flags=0x20000), STILL, 1.5, override={"count": 0.5}),
    cell("count, no flag", "0.35 0.5 1", LINE, dict(SPOTS, sequencecount=8), STILL, 1.5, override={"count": 0.5}),
    cell("sequence per period", "1 1 0.25", LINE, dict(SPOTS, rate=6, sequencecount=20, flags=0x10004, **PERIODS), STILL, 6),
    cell("child on the path", "1 0.25 1", LINE, dict(HERE, rate=0), STILL, 1.5,
         child={"emitter": dict(SPOTS, sequencecount=6), "flags": 0}),
    cell("child restarted", "0.25 1 1", LINE, dict(HERE, flags=4, **PERIODS), STILL, 0.1,
         child={"emitter": dict(SPOTS, rate=6, sequencecount=40), "flags": 2, "life": 6}),
    cell("around, count", "1 0.6 0.15", None, BESIDE, STILL, 1.5, [{"name": "mapsequencearoundcontrolpoint", "count": 8, "flags": 1}],
         override={"count": 0.5}),
    cell("around, per period", "0.65 0.35 1", None, dict(BESIDE, rate=6, flags=4, **PERIODS), STILL, 6,
         [{"name": "mapsequencearoundcontrolpoint", "count": 20, "flags": 2}]),
    cell("movement first", "1 1 1", ARC, HERE, STILL + [particle_paths.mp(endbehavior=2)], 2),
    cell("path first", "0.6 1 0.6", ARC, HERE, [particle_paths.mp(endbehavior=2), {"name": "movement", "gravity": "0 -200 0"}], 3),
    cell("turbulence, no blend", "1 0.5 0.7", None, HERE, STILL + [dict({"name": "turbulence", "speedmin": 900, "speedmax": 900}, **NEVER)], 2),
    cell("angular, no blend", "0.6 0.8 1", None, HERE, STILL + [dict({"name": "angularmovement", "force": "0 0 9"}, **NEVER)], 2,
         size=80, white=True),
    cell("box speed", "0.9 0.9 0.5", None, dict(HERE, directions="1 0 0", distancemin="30 0 0", distancemax="30 0 0", speedmin=70, speedmax=70),
         STILL, 1.5),
    cell("box speed override", "0.3 0.9 0.6", None,
         dict(HERE, directions="1 0 0", distancemin="30 0 0", distancemax="30 0 0", speedmin=70, speedmax=70), STILL, 1.5, override={"speed": 0.5}),
    cell("point velocity", "0.9 0.4 0.2", None, HERE, STILL, 2, [{"name": "inheritcontrolpointvelocity", "min": 1, "max": 1}],
         override={"speed": 0}, sway=True),
]


def system(entry, emitter, life, child=None):
    rgb = " ".join(str(round(float(c) * 255)) for c in entry["color"].split())
    data = {"emitter": [emitter], "initializer": [FIX("lifetimerandom", life), FIX("sizerandom", entry["size"]), FIX("colorrandom", rgb)]
            + entry["initializers"], "operator": entry["operators"], "renderer": [{"name": "sprite"}],
            "material": "materials/particle/%s.json" % ("square" if entry["white"] else "dot"), "maxcount": 1000,
            "flags": 1 if entry["sway"] else 0, "starttime": 0}
    if child:
        data["children"] = [child]
    return data


def make(out):
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    write = lambda path, data: json.dump(data, open(os.path.join(out, path), 'w'), indent=1)
    write('project.json', {"file": "scene.json", "type": "scene", "title": "particle options", "general": {"properties": {}}})
    for name, texture in (("dot", "particle/halo"), ("square", "util/white")):
        write('materials/particle/%s.json' % name, {"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                                                                "depthwrite": "disabled", "shader": "genericparticle", "textures": [texture]}]})
    objects = []
    for i, entry in enumerate(CELLS):
        x, y = centre(i)
        layer = {"id": 200 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": "%d %d 0" % (x, y), "scale": "1 1 1",
                 "angles": "0 0 0", "visible": True}
        if entry["sway"]:
            layer["origin"] = {"script": SWAY, "value": layer["origin"]}
        if entry["points"]:
            objects.append({"id": 100 + i, "name": "path%d" % i, "origin": "%d %d 0" % (x, y), "visible": True,
                            "path": {"closed": False, "points": [{"id": k + 1, "position": p, "mode": m} for k, (p, m) in enumerate(entry["points"])]}})
            layer["dependencies"] = [{"id": 100 + i, "index": 0, "type": "path"}]
        if entry["override"]:
            layer["instanceoverride"] = dict({"id": 300 + i}, **entry["override"])
        child = None
        if entry["child"]:
            write('particles/c%d.json' % i, system(entry, entry["child"]["emitter"], entry["child"].get("life", entry["life"])))
            child = {"name": "particles/c%d.json" % i, "type": "static", "flags": entry["child"]["flags"]}
        write('particles/p%d.json' % i, system(entry, entry["emitter"], entry["life"], child))
        objects.append(layer)
    write('scene.json', {"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                         "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                                     "cameraparallax": False}, "objects": objects})


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        particle_paths.CELLS = [(entry["label"], entry["color"], entry["points"], None, None, None) for entry in CELLS]
        particle_paths.read(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)

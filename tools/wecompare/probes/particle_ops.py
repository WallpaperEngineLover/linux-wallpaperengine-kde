#!/usr/bin/env python3
"""Single particles with one time driven operator each (movement, drag, angular movement, oscillations, size / alpha / color change,
turbulence, vortex, velocity cap; the oscillation cells use equal min and max, a particle's seed is random) in live WE and in this engine.

    particle_ops.py make <outdir> [--set2 | --set3 | --set4 | --set5 | --set6 | --set7]
    particle_ops.py list

`--set2` makes the second cell set (collisions, attraction, distance keeping, remapvalue, vortex_v2, a sphere emitter). `--set3` makes bursts of
particles (`count`) for the keys no installed wallpaper sets: `mapsequencebetweencontrolpoints` with `arcamount`, `arcdirection` and
`sizereductionamount`, `colorlist` with `huenoise`, `saturationnoise` and `valuenoise` (random, compare the colour spread), `positionoffsetrandom`
`octaves`. `--set4` makes a `ropetrail` particle with `fadealpha` / `fadesize` (the trail's alpha and width taper along its length) and
`remapvalue` operators that write a control point (`output` controlpoint, `outputcontrolpoint0` k) next to a `controlpointattract` that reads
control point j: the particle only follows when k equals j. `--set5` is what the editor writes for four elements no installed item uses (bare
`{"name": ...}` entries, every default pruned): `collisionbounds` (a particle falling on the scene's floor, bare, `stop`, `slide`, `bouncefactor`),
`inheritcontrolpointvelocity` (a scripted origin swinging sideways) and `inheritvaluefromevent` (a parent that dies, its `eventdeath` child inherits the colour). Time driven (a moving particle, a runtime sine): score with `phase_scan.py`.

WE's clock is not controllable and its frames are taken some seconds after the load, so nothing here is compared at one instant:
run `phase_scan.py` on the scene (`REFS=<refs> LWE_WORKSHOP_DIR=<root> phase_scan.py <out> <scene> --frames 30,33,36,...`) which renders
ours at many times and keeps the time that fits each WE frame best, then `ops_read.py`-style per cell scoring at that time: `read` prints
the cells' mean difference between a WE frame and our render at the matching time.

    particle_ops.py read <we frame> <ours png>
    particle_ops.py read-pair <phase_scan's <id>.png> [--setN]
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
DROP = "particle/drop"
FIX = lambda name, value: {"name": name, "min": value, "max": value}
CELLS = [
    ("gravity", {"op": [{"name": "movement", "drag": 0.0, "gravity": "0 -1.5 0"}]}),
    ("drag", {"init": [FIX("velocityrandom", "40 0 0")], "op": [{"name": "movement", "drag": 0.5, "gravity": "0 0 0"}]}),
    ("gravity + drag", {"init": [FIX("velocityrandom", "30 20 0")], "op": [{"name": "movement", "drag": 0.3, "gravity": "0 -2 0"}]}),
    ("angular", {"texture": DROP, "init": [FIX("angularvelocityrandom", "0 0 1.2")], "op": [{"name": "angularmovement", "drag": 0.0, "force": "0 0 0"}]}),
    ("angular force", {"texture": DROP, "op": [{"name": "angularmovement", "drag": 0.2, "force": "0 0 0.5"}]}),
    ("oscillate size", {"op": [{"name": "oscillatesize", "frequencymin": 0.5, "frequencymax": 0.5, "scalemin": 0.5, "scalemax": 1.5,
                                 "phasemin": 0.0, "phasemax": 0.0}]}),
    ("oscillate alpha", {"op": [{"name": "oscillatealpha", "frequencymin": 0.4, "frequencymax": 0.4, "scalemin": 0.0, "scalemax": 1.0,
                                  "phasemin": 0.0, "phasemax": 0.0}]}),
    ("oscillate x", {"op": [{"name": "oscillateposition", "frequencymin": 0.5, "frequencymax": 0.5, "scalemin": 60.0, "scalemax": 60.0,
                              "phasemin": 0.0, "phasemax": 0.0, "mask": "1 0 0"}]}),
    ("oscillate x 2", {"op": [{"name": "oscillateposition", "frequencymin": 1.3, "frequencymax": 1.3, "scalemin": 40.0, "scalemax": 40.0,
                                "phasemin": 0.5, "phasemax": 0.5, "mask": "1 0 0"}]}),
    ("size change", {"life": 20.0, "op": [{"name": "sizechange", "startvalue": 1.0, "endvalue": 3.0, "starttime": 0.0, "endtime": 1.0}]}),
    ("alpha fade", {"life": 14.0, "op": [{"name": "alphafade", "fadeintime": 0.0, "fadeouttime": 0.2}]}),
    ("color change", {"life": 20.0, "op": [{"name": "colorchange", "startvalue": "1 1 1", "endvalue": "1 0 0.3", "starttime": 0.0, "endtime": 1.0}]}),
    ("alpha change", {"life": 20.0, "op": [{"name": "alphachange", "startvalue": 1.0, "endvalue": 0.1, "starttime": 0.0, "endtime": 1.0}]}),
    ("turbulence", {"origin": "37 23 0", "op": [{"name": "movement", "drag": 0.5, "gravity": "0 0 0"}, {"name": "turbulence", "scale": 0.01, "speedmin": 80.0, "speedmax": 80.0, "timescale": 1.0, "mask": "1 1 0",
                             "phasemin": 0.0, "phasemax": 0.0}]}),
    ("vortex", {"origin": "100 0 0", "op": [{"name": "vortex", "controlpoint": 0, "axis": "0 0 1", "distanceinner": 20.0, "distanceouter": 400.0,
                                              "speedinner": 12.0, "speedouter": 4.0, "centerforce": 0.0},
                                             {"name": "movement", "drag": 1.0, "gravity": "0 0 0"}]}),
    ("cap velocity", {"init": [FIX("velocityrandom", "300 0 0")], "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}, {"name": "capvelocity", "maxspeed": 12.0}]}),
]
CELLS2 = [
    ("collision plane bounce", {"origin": "0 90 0", "op": [{"name": "movement", "drag": 0.0, "gravity": "0 -6 0"},
                                                          {"name": "collisionplane", "plane": "0 1 0", "distance": 0.0, "bouncefactor": 0.6}]}),
    ("collision plane stop", {"origin": "0 90 0", "op": [{"name": "movement", "drag": 0.0, "gravity": "0 -6 0"},
                                                        {"name": "collisionplane", "plane": "0 1 0", "distance": 0.0, "collisionbehavior": "stop"}]}),
    ("collision plane slide", {"origin": "-100 90 0", "init": [FIX("velocityrandom", "25 0 0")],
                               "op": [{"name": "movement", "drag": 0.0, "gravity": "0 -6 0"},
                                      {"name": "collisionplane", "plane": "0 1 0", "distance": 0.0, "collisionbehavior": "slide"}]}),
    ("collision sphere", {"origin": "110 0 0", "init": [FIX("velocityrandom", "-25 4 0")],
                          "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"},
                                 {"name": "collisionsphere", "radius": 60.0, "bouncefactor": 0.8}]}),
    ("collision box", {"origin": "110 0 0", "init": [FIX("velocityrandom", "-25 4 0")],
                       "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"},
                              {"name": "collisionbox", "size": "60 60 60", "bouncefactor": 0.8}]}),
    ("attract", {"origin": "100 0 0", "op": [{"name": "controlpointattract", "controlpoint": 0, "scale": 8.0, "threshold": 400.0}]}),
    ("maintain distance", {"origin": "30 0 0", "init": [FIX("velocityrandom", "10 0 0")],
                           "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"},
                                  {"name": "maintaindistancetocontrolpoint", "controlpoint": 0, "distance": 80.0}]}),
    ("reduce movement", {"origin": "-100 0 0", "init": [FIX("velocityrandom", "40 0 0")],
                         "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"},
                                {"name": "reducemovementnearcontrolpoint", "controlpoint": 0, "distanceinner": 20.0, "distanceouter": 150.0,
                                 "reductioninner": 90.0, "reductionouter": 0.0}]}),
    ("remap size by lifetime", {"life": 20.0, "op": [{"name": "remapvalue", "input": "lifetimefraction", "output": "size", "operation": "remap",
                                                       "inputrangemin": 0.0, "inputrangemax": 1.0, "outputrangemin": 1.0, "outputrangemax": 3.0}]}),
    ("remap opacity by runtime", {"op": [{"name": "remapvalue", "input": "runtime", "output": "opacity", "operation": "remap",
                                           "transformfunction": "sine", "inputrangemin": 0.0, "inputrangemax": 10.0, "outputrangemin": 0.1,
                                           "outputrangemax": 1.0}]}),
    ("vortex v2", {"origin": "100 0 0", "op": [{"name": "vortex_v2", "controlpoint": 0, "axis": "0 0 1", "distanceinner": 20.0, "distanceouter": 400.0,
                                                  "speedinner": 12.0, "speedouter": 4.0, "centerforce": 1.0, "flags": 2},
                                                 {"name": "movement", "drag": 1.0, "gravity": "0 0 0"}]}),
    ("sphere emitter", {"emitter": {"name": "sphererandom", "distancemax": 40, "distancemin": 0}, "op": []}),
]
CP1 = lambda offset: [{"id": 0, "flags": 0, "offset": "0 0 0", "parentcontrolpoint": 0},
                      {"id": 1, "flags": 0, "offset": offset, "parentcontrolpoint": 0}]
SEQ = lambda **kw: dict({"name": "mapsequencebetweencontrolpoints", "count": 10.0, "flags": 23}, **kw)
CELLS3 = [
    ("seq flags 1", {"count": 10, "origin": "-150 0 0", "controlpoint": CP1("300 0 0"), "init": [SEQ(flags=1, arcamount=0.8, sizereductionamount=0.4)]}),
    ("seq flags 2", {"count": 10, "origin": "-150 0 0", "controlpoint": CP1("300 0 0"), "init": [SEQ(flags=2, arcamount=0.8, sizereductionamount=0.4)]}),
    ("seq flags 4", {"count": 10, "origin": "-150 0 0", "controlpoint": CP1("300 0 0"), "init": [SEQ(flags=4, arcamount=0.8, sizereductionamount=0.4)]}),
    ("seq flags 8", {"count": 10, "origin": "-150 0 0", "controlpoint": CP1("300 0 0"), "init": [SEQ(flags=8, arcamount=0.8, sizereductionamount=0.4)]}),
    ("seq flags 16", {"count": 10, "origin": "-150 0 0", "controlpoint": CP1("300 0 0"), "init": [SEQ(flags=16, arcamount=0.8, sizereductionamount=0.4)]}),
    ("colorlist plain", {"count": 40, "emitter": {"distancemin": "-150 -80 0", "distancemax": "150 80 0"}, "init": [{"name": "colorlist", "colors": ["1 0 0", "0 0 1"]}]}),
    ("colorlist hue .3", {"count": 40, "emitter": {"distancemin": "-150 -80 0", "distancemax": "150 80 0"}, "init": [{"name": "colorlist", "colors": ["1 0 0", "0 0 1"], "huenoise": 0.3}]}),
    ("colorlist sat .6", {"count": 40, "emitter": {"distancemin": "-150 -80 0", "distancemax": "150 80 0"}, "init": [{"name": "colorlist", "colors": ["1 0 0", "0 0 1"], "saturationnoise": 0.6}]}),
    ("colorlist val .6", {"count": 40, "emitter": {"distancemin": "-150 -80 0", "distancemax": "150 80 0"}, "init": [{"name": "colorlist", "colors": ["1 0 0", "0 0 1"], "valuenoise": 0.6}]}),
    ("seq flags 0 arc x", {"count": 10, "origin": "-150 0 0", "controlpoint": CP1("300 0 0"), "init": [SEQ(flags=0, arcamount=0.8, arcdirection="1 0 0", sizereductionamount=0.4)]}),
    ("seq flags 31 arc -y", {"count": 10, "origin": "-150 0 0", "controlpoint": CP1("300 0 0"), "init": [SEQ(flags=31, arcamount=0.8, arcdirection="0 -1 0", sizereductionamount=0.4)]}),
]
TRAIL = lambda **kw: {"name": "ropetrail", "length": 0.5, "segments": 6, **kw}
MOVER = [FIX("velocityrandom", "250 0 0")]
STREAM = {"life": 1.0, "count": 16, "emitter": {"rate": 5, "instantaneous": 0}}
CELLS4 = [
    ("trail plain", {**STREAM, "origin": "-150 0 0", "init": MOVER, "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}], "renderer": [TRAIL()]}),
    ("trail fadealpha", {**STREAM, "origin": "-150 0 0", "init": MOVER, "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}], "renderer": [TRAIL(fadealpha=True)]}),
    ("trail fadesize", {**STREAM, "origin": "-150 0 0", "init": MOVER, "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}], "renderer": [TRAIL(fadesize=True)]}),
    ("trail both", {**STREAM, "origin": "-150 0 0", "init": MOVER, "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}], "renderer": [TRAIL(fadealpha=True, fadesize=True)]}),
]
CP_WRITE = lambda k: {"name": "remapvalue", "input": "runtime", "output": "controlpoint", "outputcontrolpoint0": k, "operation": "remap",
                      "transformfunction": "sine", "inputrangemin": 0.0, "inputrangemax": 10.0, "outputrangemin": "0 0 0", "outputrangemax": "120 0 0"}
CP_READ = lambda j: {"name": "controlpointattract", "controlpoint": j, "scale": 8.0, "threshold": 600.0}
CELLS4 += [
    ("write cp2 read cp2", {"origin": "-100 0 0", "op": [CP_WRITE(2), CP_READ(2)]}),
    ("write cp2 read cp1", {"origin": "-100 0 0", "op": [CP_WRITE(2), CP_READ(1)]}),
    ("write cp1 read cp1", {"origin": "-100 0 0", "op": [CP_WRITE(1), CP_READ(1)]}),
    ("write cp5 read cp5", {"origin": "-100 0 0", "op": [CP_WRITE(5), CP_READ(5)]}),
]

FALL = [{"name": "movement", "drag": 0.0, "gravity": "0 -500 0"}]
FLOOR = lambda **kw: {"name": "collisionbounds", **kw}
SWING = "'use strict';\nexport function update(value) {\n\treturn new Vec3(%s + 90 * Math.sin(engine.runtime * 1.5), value.y, value.z);\n}\n"
CHILD = {"emitter": [{"name": "sphererandom", "id": 1, "rate": 0, "instantaneous": 6, "distancemax": 25, "distancemin": 5, "origin": "0 0 0"}],
         "initializer": [FIX("lifetimerandom", 2.5), FIX("sizerandom", 40), FIX("colorrandom", "255 255 255")],
         "operator": [{"name": "inheritvaluefromevent"}], "renderer": [{"name": "sprite"}], "maxcount": 40, "flags": 0, "starttime": 0}
PARENT_OPS = [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}]
RED = [{"name": "colorrandom", "min": "255 0 0", "max": "255 0 0"}]
EVENT = lambda extra=None: {"life": 1.5, "count": 3, "emitter": {"rate": 1.0, "instantaneous": 0}, "init": RED, "op": PARENT_OPS,
                           "children": [{"id": 30, "name": "particles/child.json", "type": "eventdeath"}], "extra": {"child.json": CHILD}}
RISE = [{"name": "movement", "drag": 0.0, "gravity": "0 500 0"}]
CEIL = lambda **kw: {"name": "collisionbounds", **kw}
CHILD_PLAIN = dict(CHILD, operator=[])
CHILD_NOCOLOR = dict(CHILD, operator=[], initializer=[FIX("lifetimerandom", 2.5), FIX("sizerandom", 40)])
CHILD_INITIAL = dict(CHILD, operator=[], initializer=CHILD["initializer"] + [{"name": "inheritinitialvaluefromevent"}])
EV = lambda child, **kw: {**EVENT(), "extra": {"child.json": child}, **kw}
LEFT = lambda drag, **kw: {"origin": "-100 0 0", "init": [FIX("velocityrandom", "-300 0 0")],
                           "op": [{"name": "movement", "drag": drag, "gravity": "0 0 0"}, {"name": "collisionbounds", **kw}]}
_cells = {
    0: ("bounds stop", LEFT(0.0, collisionbehavior="stop")),
    5: ("bounds bare, drag 1.5", LEFT(1.5)),
    10: ("bounds bounce .9, drag 3", LEFT(3.0, bouncefactor=0.9)),
    15: ("no bounds, drag 1.5", {"origin": "-100 0 0", "init": [FIX("velocityrandom", "-300 0 0")],
                                 "op": [{"name": "movement", "drag": 1.5, "gravity": "0 0 0"}]}),
    1: ("event op bare", EVENT()),
    2: ("event op, parent green", {**EVENT(), "init": [{"name": "colorrandom", "min": "0 255 0", "max": "0 255 0"}]}),
    3: ("event no op", EV(CHILD_PLAIN)),
    4: ("event no op no color", EV(CHILD_NOCOLOR)),
    6: ("event initial inherit", EV(CHILD_INITIAL)),
    7: ("cpvel bare", {**STREAM, "origin": "-100 0 0", "origin_script": SWING, "op": PARENT_OPS, "init": [{"name": "inheritcontrolpointvelocity"}]}),
    8: ("cpvel 1..1", {**STREAM, "origin": "-100 0 0", "origin_script": SWING, "op": PARENT_OPS, "init": [{"name": "inheritcontrolpointvelocity", "min": 1.0, "max": 1.0}]}),
    9: ("cpvel none", {**STREAM, "origin": "-100 0 0", "origin_script": SWING, "op": PARENT_OPS}),
}
CELLS5 = [_cells.get(i, ("empty", {"op": []})) for i in range(20)]
FAST = "'use strict';\nexport function update(value) {\n\treturn new Vec3(%s + 150 * Math.sin(engine.runtime * 8.0), value.y, value.z);\n}\n"
FASTCELL = lambda init: {**STREAM, "flags": 1, "origin": "-100 0 0", "origin_script": FAST, "op": PARENT_OPS, "init": init}
CELLS6 = [
    ("cpvel fast bare", FASTCELL([{"name": "inheritcontrolpointvelocity"}])),
    ("cpvel fast 1..1", FASTCELL([{"name": "inheritcontrolpointvelocity", "min": 1.0, "max": 1.0}])),
    ("cpvel fast 0.3", FASTCELL([{"name": "inheritcontrolpointvelocity", "min": 0.3, "max": 0.3}])),
    ("cpvel fast none", FASTCELL([])),
] + [("empty", {"op": []})] * 16
COLS = 5


WINDOW = {"blendinstart": 0.2, "blendinend": 0.4, "blendoutstart": 0.7, "blendoutend": 0.9}
OSC = lambda name, extra, **kw: {"name": name, "frequencymin": 0.5, "frequencymax": 0.5, "phasemin": 0.0, "phasemax": 0.0, **extra, **kw}
PERIODIC = lambda **kw: {"name": "boxrandom", "rate": 20.0, "minperiodicdelay": 1.0, "maxperiodicdelay": 1.0, "minperiodicduration": 0.5,
                         "maxperiodicduration": 0.5, "flags": 4, "distancemin": "0 0 0", "distancemax": "0 0 0", **kw}
STREAMER = {"origin": "-150 0 0", "init": [FIX("velocityrandom", "100 0 0")], "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}]}
AROUND = lambda mode: {"count": 12, "init": [{"name": "mapsequencearoundcontrolpoint", "count": 12.0, "controlpoint": 0, "bounds": "0 0.5 0",
                                              "speedmin": "0 0 0", "speedmax": "0 0 0", "limitbehavior": mode}]}
BETWEEN = lambda mode: {"count": 12, "origin": "-150 0 0", "controlpoint": CP1("300 0 0"),
                        "init": [SEQ(count=6.0, bounds="0 0.5 0", limitbehavior=mode)]}
CELLS7 = [
    ("size osc windowed", {"life": 10.0, "op": [OSC("oscillatesize", {"scalemin": 0.5, "scalemax": 1.5}, **WINDOW)]}),
    ("size osc plain", {"life": 10.0, "op": [OSC("oscillatesize", {"scalemin": 0.5, "scalemax": 1.5})]}),
    ("alpha osc windowed", {"life": 10.0, "op": [OSC("oscillatealpha", {"scalemin": 0.0, "scalemax": 1.0}, **WINDOW)]}),
    ("pos osc windowed", {"life": 10.0, "op": [OSC("oscillateposition", {"scalemin": 60.0, "scalemax": 60.0, "mask": "1 0 0"}, **WINDOW)]}),
    ("pos osc plain", {"life": 10.0, "op": [OSC("oscillateposition", {"scalemin": 60.0, "scalemax": 60.0, "mask": "1 0 0"})]}),
    ("cap velocity windowed", {"life": 10.0, "init": [FIX("velocityrandom", "300 0 0")],
                               "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"}, {"name": "capvelocity", "maxspeed": 12.0, **WINDOW}]}),
    ("remap windowed", {"life": 10.0, "op": [{"name": "remapvalue", "input": "lifetimefraction", "output": "size", "operation": "remap",
                                              "inputrangemin": 0.0, "inputrangemax": 1.0, "outputrangemin": 1.0, "outputrangemax": 3.0, **WINDOW}]}),
    ("maintain dist windowed", {"life": 10.0, "origin": "30 0 0", "init": [FIX("velocityrandom", "10 0 0")],
                                "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"},
                                       {"name": "maintaindistancetocontrolpoint", "controlpoint": 0, "distance": 80.0, **WINDOW}]}),
    ("maintain dist variable", {"origin": "30 0 0", "init": [FIX("velocityrandom", "10 0 0")],
                                "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"},
                                       {"name": "maintaindistancetocontrolpoint", "controlpoint": 0, "distance": 80.0, "variablestrength": 0.5}]}),
    ("reduce windowed", {"life": 10.0, "origin": "-100 0 0", "init": [FIX("velocityrandom", "40 0 0")],
                         "op": [{"name": "movement", "drag": 0.0, "gravity": "0 0 0"},
                                {"name": "reducemovementnearcontrolpoint", "controlpoint": 0, "distanceinner": 20.0, "distanceouter": 150.0,
                                 "reductioninner": 90.0, "reductionouter": 0.0, **WINDOW}]}),
    ("periodic 1 s / 0.5 s", {**STREAMER, "life": 3.0, "count": 40, "emitter": PERIODIC()}),
    ("periodic max 3", {**STREAMER, "life": 3.0, "count": 40, "emitter": PERIODIC(maxtoemitperperiod=3)}),
    ("emitter delay/duration", {**STREAMER, "life": 3.0, "count": 40, "emitter": {"name": "boxrandom", "rate": 20.0, "delay": 1.0, "duration": 0.5,
                                                                                "distancemin": "0 0 0", "distancemax": "0 0 0"}}),
    ("around cp repeat", AROUND("repeat")),
    ("around cp mirror", AROUND("mirror")),
    ("between repeat", BETWEEN("repeat")),
    ("between mirror", BETWEEN("mirror")),
] + [("empty", {"op": []})] * 3


def centre(i):
    return 190 + (i % COLS) * 385, 880 - (i // COLS) * 280


def make(out, cells=None):
    cells = cells if cells is not None else CELLS
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "particle ops", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, (label, spec) in enumerate(cells):
        json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                               "shader": spec.get("material", "genericparticle"), "textures": [spec.get("texture", "particle/halo")]}]},
                  open(out + '/materials/particle/m%d.json' % i, 'w'))
        life = spec.get("life", 100000)
        init = [FIX("lifetimerandom", life), FIX("sizerandom", 70)] + spec.get("init", [])
        count = spec.get("count", 1)
        emitter = {"name": "boxrandom", "id": 1, "rate": 0, "instantaneous": count, "distancemax": "0 0 0", "distancemin": "0 0 0",
                   "origin": spec.get("origin", "0 0 0")}
        emitter.update(spec.get("emitter", {}))
        json.dump({"emitter": [emitter],
                   "initializer": init, "operator": spec.get("op", []), "renderer": spec.get("renderer", [{"name": "sprite"}]),
                   "material": "materials/particle/m%d.json" % i, "maxcount": count, "flags": spec.get("flags", 0), "starttime": 0,
                   **({"controlpoint": spec["controlpoint"]} if "controlpoint" in spec else {}),
                   **({"children": spec["children"]} if "children" in spec else {})},
                  open(out + '/particles/p%d.json' % i, 'w'), indent=1)
        for fname, body in spec.get("extra", {}).items():
            json.dump(dict(body, material="materials/particle/m%d.json" % i), open(out + '/particles/' + fname, 'w'), indent=1)
        x, y = centre(i)
        origin = "%d %d 0" % (x, y)
        if "origin_script" in spec:
            origin = {"script": spec["origin_script"] % x, "value": origin}
        objects.append({"id": 20 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": origin, "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True})
    if cells is not CELLS6:
        objects.insert(0, {"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path, cells=None):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    score(we, ours, cells)


def read_pair(pair_path, cells=None):
    """phase_scan.py's `<id>.png` (WE | ours, each half size) instead of two pictures"""
    pair = Image.open(pair_path).convert('RGB')
    half = pair.width // 2
    score(pair.crop((0, 0, half, pair.height)).resize((1916, 1050)), pair.crop((half, 0, pair.width, pair.height)).resize((1916, 1050)), cells)


def score(we, ours, cells=None):
    cells = cells if cells is not None else CELLS
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, (label, _) in enumerate(cells):
        x, y = centre(i)
        box = (max(0, int((x - 190) * kx)), max(0, int((1080 - y - 140) * ky)), int((x + 190) * kx), int((1080 - y + 140) * ky))
        d = np.abs(a[box[1]:box[3], box[0]:box[2]] - b[box[1]:box[3], box[0]:box[2]])
        print('%2d %-16s mean diff %6.2f  big %.4f' % (i, label, d.mean(), (d.max(2) > 40).mean()))


if __name__ == '__main__':
    if len(sys.argv) >= 2 and sys.argv[1] == 'list':
        for i, (label, _) in enumerate(CELLS):
            print(i, label)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], (CELLS7 if '--set7' in sys.argv else CELLS6 if '--set6' in sys.argv else CELLS5 if '--set5' in sys.argv else CELLS4 if '--set4' in sys.argv else CELLS3 if '--set3' in sys.argv else CELLS2 if '--set2' in sys.argv else None))
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read-pair':
        read_pair(sys.argv[2], (CELLS7 if '--set7' in sys.argv else CELLS6 if '--set6' in sys.argv else CELLS5 if '--set5' in sys.argv else CELLS4 if '--set4' in sys.argv else CELLS3 if '--set3' in sys.argv else CELLS2 if '--set2' in sys.argv else None))
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3], (CELLS7 if '--set7' in sys.argv else CELLS6 if '--set6' in sys.argv else CELLS5 if '--set5' in sys.argv else CELLS4 if '--set4' in sys.argv else CELLS3 if '--set3' in sys.argv else CELLS2 if '--set2' in sys.argv else None))
    else:
        sys.exit(__doc__)

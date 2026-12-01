#!/usr/bin/env python3
"""Distance fog, height fog and the other perspective scene settings, in live WE and in this engine.

    fog_scene.py list
    fog_scene.py make <outdir> <case>
    fog_scene.py read <we frame> <ours png>

A perspective camera (fov 50) looks over six `genericimage4` image layers (FOG combo on, LIGHTING off) at different depths and
heights, so a fog that depends on the distance to the eye and one that depends on the height both have something to change.
A case is a set of `general` keys (names of the scene's `general` object: `fogdistance`, `fogdistancecolor`, `fogdistancestart`,
`fogdistanceend`, `fogdistancestartdensity`, `fogdistanceenddensity` and the same with `fogheight`, plus `camerafade` and
`perspectiveoverridefov`).
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'

DIST = {"fogdistance": True, "fogdistancecolor": "0.8 0.9 1", "fogdistancestart": 600.0, "fogdistanceend": 2600.0,
        "fogdistancestartdensity": 0.0, "fogdistanceenddensity": 1.0}
HEIGHT = {"fogheight": True, "fogheightcolor": "1 0.55 0.2", "fogheightstart": 300.0, "fogheightend": -300.0,
          "fogheightstartdensity": 0.0, "fogheightenddensity": 1.0}
CASES = {
    "none": {},
    "dist": DIST,
    "dist_dense": dict(DIST, fogdistanceenddensity=0.6, fogdistancestartdensity=0.2, fogdistancecolor="0.2 0.2 0.5"),
    "dist_near": dict(DIST, fogdistancestart=200.0, fogdistanceend=1000.0),
    "height": HEIGHT,
    "height_dense": dict(HEIGHT, fogheightstartdensity=0.3, fogheightenddensity=0.8, fogheightcolor="0.1 0.5 0.2"),
    "height_up": dict(HEIGHT, fogheightstart=-300.0, fogheightend=300.0),
    "both": dict(DIST, **HEIGHT),
    "fov90": {"perspectiveoverridefov": 90.0},
    "camerafade": {"camerafade": True},
}
SPEC = [("0 0 -400", "0 0 0", "1 1 1", 1200), ("-500 150 0", "0 30 0", "1 1 1", 600), ("500 -150 0", "0 -30 10", "1 1 1", 600),
        ("0 300 200", "40 0 0", "1 1 1", 500), ("-300 -250 300", "0 0 25", "1 1 1", 400), ("350 -250 -900", "20 20 20", "1.3 0.8 1", 700)]


def make(out, case):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "fog " + case, "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"passes": [{"blending": "translucent", "combos": {"LIGHTING": 0, "FOG": 1}, "constantshadervalues": {}, "cullmode": "nocull",
                           "depthtest": "enabled", "depthwrite": "enabled", "shader": "genericimage4", "textures": ["centurion 1080p_bg"]}]},
              open(out + '/materials/fogtest.json', 'w'), indent=1)
    json.dump({"autosize": True, "material": "materials/fogtest.json"}, open(out + '/models/fogtest.json', 'w'))
    objects = []
    for i, (origin, angles, scale, size) in enumerate(SPEC):
        objects.append({"id": 10 + i, "name": "p%d" % i, "image": "models/fogtest.json", "origin": origin, "angles": angles, "scale": scale,
                        "size": "%d %d" % (size, size * 9 // 16), "alpha": 1.0, "color": "1 1 1", "visible": True})
    general = {"orthogonalprojection": None, "fov": 50.0, "nearz": 1.0, "farz": 10000.0, "clearcolor": "0.1 0.1 0.3", "bloom": False,
               "cameraparallax": False}
    general.update(CASES[case])
    json.dump({"version": 3, "camera": {"center": "0 0 0", "eye": "0 200 1200", "up": "0 1 0"}, "general": general, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    d = np.abs(a - b)
    print('mean diff %.3f  big %.4f  max %.0f' % (d.mean(), (d.max(2) > 30).mean(), d.max()))


if __name__ == '__main__':
    if sys.argv[1:2] == ['list']:
        print(' '.join(CASES))
    elif len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

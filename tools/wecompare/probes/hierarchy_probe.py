#!/usr/bin/env python3
"""Parent and child layers: groups with their own origin, angles, scale, alpha and visibility, children placed in the
parent's space, nested twice, an image as parent of an image, in live WE and in this engine.

    hierarchy_probe.py make <outdir>
"""
import json
import os
import subprocess
import sys

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "hierarchy", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    img = "models/centurion 1080p.json"
    objs = []

    def image(i, name, origin, size, parent=None, **kw):
        o = {"id": i, "name": name, "image": img, "origin": origin, "size": size, "visible": True}
        if parent:
            o["parent"] = parent
        o.update(kw)
        objs.append(o)

    def group(i, name, origin, parent=None, **kw):
        o = {"id": i, "name": name, "origin": origin, "visible": True}
        if parent:
            o["parent"] = parent
        o.update(kw)
        objs.append(o)

    group(100, "g1", "300 800 0")
    image(101, "g1a", "0 0 0", "220 120", 100)
    image(102, "g1b", "260 0 0", "220 120", 100)
    group(110, "g2", "1000 800 0", angles="0 0 30")
    image(111, "g2a", "0 0 0", "220 120", 110)
    image(112, "g2b", "260 0 0", "220 120", 110)
    group(120, "g3", "1500 800 0", scale="0.5 1.5 1")
    image(121, "g3a", "0 0 0", "220 120", 120)
    image(122, "g3b", "260 0 0", "220 120", 120)
    group(130, "g4", "300 400 0", angles="0 0 20", scale="1.2 1.2 1")
    group(131, "g4in", "250 0 0", 130, angles="0 0 -45", scale="0.8 0.8 1")
    image(132, "g4a", "0 0 0", "200 110", 131)
    image(133, "g4b", "0 0 0", "160 90", 130)
    group(140, "g5", "900 400 0", alpha=0.5)
    image(141, "g5a", "0 0 0", "220 120", 140)
    image(142, "g5b", "230 0 0", "220 120", 140, alpha=0.5)
    group(150, "g6", "1500 400 0", visible=False)
    image(151, "g6a", "0 0 0", "220 120", 150)
    image(160, "p7", "400 150 0", "260 140", angles="0 0 -15")
    image(161, "p7c", "200 0 0", "130 70", 160)
    group(170, "g8", "1000 150 0", angles="0 30 0")
    image(171, "g8a", "0 0 0", "260 140", 170)
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": False}, "objects": objs}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        sys.exit(__doc__)

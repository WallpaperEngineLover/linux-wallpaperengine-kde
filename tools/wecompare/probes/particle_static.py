#!/usr/bin/env python3
"""Single non moving particles with one property each (size, colour, alpha, rotation, instanceoverride, blending, the object's
own angles and scale, two renderers) in live WE and in this engine.

    particle_static.py make <outdir>
    particle_static.py read <we frame> <ours png> [--write <dir>]
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
CELLS = [
    ("base", {}, {}),
    ("size 150", {"init": [{"name": "sizerandom", "min": 150, "max": 150}]}, {}),
    ("color", {"init": [{"name": "colorrandom", "min": "255 120 40", "max": "255 120 40"}]}, {}),
    ("alpha .4", {"init": [{"name": "alpharandom", "min": 0.4, "max": 0.4}]}, {}),
    ("rotation 40", {"init": [{"name": "rotationrandom", "min": "0 0 0.7", "max": "0 0 0.7"}]}, {}),
    ("additive", {"blending": "additive"}, {}),
    ("override size 2", {}, {"instanceoverride": {"size": 2.0}}),
    ("override alpha .5", {}, {"instanceoverride": {"alpha": 0.5}}),
    ("override color", {}, {"instanceoverride": {"colorn": "0.3 1 0.3"}}),
    ("obj angles 30", {}, {"angles": "0 0 30"}),
    ("obj scale 2 .5", {}, {"scale": "2 0.5 1"}),
    ("lifetime fade", {"op": [{"name": "alphafade", "fadeintime": 0.0, "fadeouttime": 0.5}]}, {}),
    ("size change", {"op": [{"name": "sizechange", "startvalue": 1.0, "endvalue": 1.0, "starttime": 0.0, "endtime": 1.0}]}, {}),
    ("colorchange", {"op": [{"name": "colorchange", "startvalue": "1 0.3 0.3", "endvalue": "1 0.3 0.3", "starttime": 0.0, "endtime": 1.0}]}, {}),
    ("trail renderer", {"renderer": {"name": "spritetrail", "length": 1.0, "maxlength": 20}}, {}),
    ("texture drop", {"texture": "particle/drop"}, {}),
]
COLS = 5


def centre(i):
    return 190 + (i % COLS) * 385, 880 - (i // COLS) * 280


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "particle static", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, (label, spec, objextra) in enumerate(CELLS):
        material = {"passes": [{"blending": spec.get("blending", "translucent"), "cullmode": "nocull", "depthtest": "disabled",
                                "depthwrite": "disabled", "shader": "genericparticle", "textures": [spec.get("texture", "particle/halo")]}]}
        json.dump(material, open(out + '/materials/particle/m%d.json' % i, 'w'))
        init = [{"name": "lifetimerandom", "min": 100000, "max": 100000}, {"name": "sizerandom", "min": 90, "max": 90}] + spec.get("init", [])
        names = {}
        for item in init:
            names[item["name"]] = item
        json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": 0, "instantaneous": 1, "distancemax": "0 0 0", "distancemin": "0 0 0", "origin": "0 0 0"}],
                   "initializer": list(names.values()), "operator": spec.get("op", []),
                   "renderer": [spec.get("renderer", {"name": "sprite"})], "material": "materials/particle/m%d.json" % i,
                   "maxcount": 1, "flags": 0, "starttime": 0}, open(out + '/particles/p%d.json' % i, 'w'), indent=1)
        x, y = centre(i)
        obj = {"id": 20 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": "%d %d 0" % (x, y), "scale": "1 1 1", "angles": "0 0 0",
               "visible": True}
        obj.update(objextra)
        objects.append(obj)
    objects.insert(0, {"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path, write=None):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, (label, _, _) in enumerate(CELLS):
        x, y = centre(i)
        box = (max(0, int((x - 170) * kx)), max(0, int((1080 - y - 130) * ky)), int((x + 170) * kx), int((1080 - y + 130) * ky))
        d = np.abs(a[box[1]:box[3], box[0]:box[2]] - b[box[1]:box[3], box[0]:box[2]])
        print('%2d %-18s mean diff %6.2f  big %.4f' % (i, label, d.mean(), (d.max(2) > 40).mean()))
        if write and d.mean() > 0.3:
            w, h = box[2] - box[0], box[3] - box[1]
            im = Image.new('RGB', (w * 2 + 4, h), (90, 0, 0))
            im.paste(we.crop(box), (0, 0))
            im.paste(ours.crop(box), (w + 4, 0))
            im.save('%s/cell_%02d.png' % (write, i))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3], sys.argv[sys.argv.index('--write') + 1] if '--write' in sys.argv else None)
    else:
        sys.exit(__doc__)

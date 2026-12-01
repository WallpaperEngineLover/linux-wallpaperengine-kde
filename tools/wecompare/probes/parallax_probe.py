#!/usr/bin/env python3
"""Camera parallax with the pointer away from the centre: image tiles with different parallaxDepth over Knight's background,
`general.cameraparallax` on, in live WE (`wine/we_cursor.sh`, pointer warped and left to settle) and in this engine
(`LWE_HEADLESS_CURSOR=x,y`, fractions of the output from the bottom left).

    parallax_probe.py make <outdir> [--amount 1.0] [--delay 0.1] [--influence 1.0]
    parallax_probe.py plan we|ours <fx> <fy>      fx, fy as fractions from the top left
    parallax_probe.py read <we frame> <ours png>
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
DEPTHS = [0.0, 0.5, 1.0, 2.0, -1.0]


def make(out, amount=1.0, delay=0.1, influence=1.0):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "parallax", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = [{"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "2200 1240", "visible": True,
                "parallaxDepth": "0.3 0.3"}]
    for i, depth in enumerate(DEPTHS):
        objects.append({"id": 20 + i, "name": "t%d" % i, "image": "models/centurion 1080p.json", "origin": "%d 540 0" % (230 + i * 370),
                        "size": "330 200", "visible": True, "parallaxDepth": "%g %g" % (depth, depth), "alpha": 0.9})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": True, "cameraparallaxamount": amount, "cameraparallaxdelay": delay,
                           "cameraparallaxmouseinfluence": influence}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def plan(kind, fx, fy):
    if kind == 'we':
        return '%d,%d' % (round(4 + fx * 1920), round(30 + fy * 1058))
    return '%.5f,%.5f' % (fx, 1 - fy)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    d = np.abs(a - b)
    print('whole  mean diff %.3f big %.4f max %.0f' % (d.mean(), (d.max(2) > 30).mean(), d.max()))
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, depth in enumerate(DEPTHS):
        x = 230 + i * 370
        box = (int((x - 165) * kx), int((1080 - 540 - 100) * ky), int((x + 165) * kx), int((1080 - 540 + 100) * ky))
        dd = np.abs(a[box[1]:box[3], box[0]:box[2]] - b[box[1]:box[3], box[0]:box[2]])
        print('depth %5.1f  mean diff %.3f' % (depth, dd.mean()))


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 3 and a[1] == 'make':
        make(a[2], float(a[a.index('--amount') + 1]) if '--amount' in a else 1.0, float(a[a.index('--delay') + 1]) if '--delay' in a else 0.1,
             float(a[a.index('--influence') + 1]) if '--influence' in a else 1.0)
    elif len(a) >= 5 and a[1] == 'plan':
        print(plan(a[2], float(a[3]), float(a[4])))
    elif len(a) >= 4 and a[1] == 'read':
        read(a[2], a[3])
    else:
        sys.exit(__doc__)

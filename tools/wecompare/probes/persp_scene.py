#!/usr/bin/env python3
"""A perspective camera scene (orthogonalprojection null, a fov, an eye above and in front of the layers) with image layers at
different depths, turned in all three axes, one scaled and mirrored, in live WE and in this engine.

    persp_scene.py make <outdir> [--fov 50] [--eye "0 300 1200"]
    persp_scene.py read <we frame> <ours png>
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'


def make(out, fov=50.0, eye="0 200 1200", center="0 0 0"):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "perspective scene", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    spec = [("0 0 -400", "0 0 0", "1 1 1", 1200), ("-500 0 0", "0 30 0", "1 1 1", 600), ("500 0 0", "0 -30 10", "1 1 1", 600),
            ("0 300 200", "40 0 0", "1 1 1", 500), ("-300 -250 300", "0 0 25", "-1 1 1", 400), ("350 -250 100", "20 20 20", "1.3 0.8 1", 400)]
    objects = []
    for i, (origin, angles, scale, size) in enumerate(spec):
        objects.append({"id": 10 + i, "name": "p%d" % i, "image": "models/centurion 1080p.json", "origin": origin, "angles": angles,
                        "scale": scale, "size": "%d %d" % (size, size * 9 // 16), "alpha": 1.0, "color": "1 1 1", "visible": True})
    json.dump({"version": 3, "camera": {"center": center, "eye": eye, "up": "0 1 0"},
               "general": {"orthogonalprojection": None, "fov": fov, "nearz": 1.0, "farz": 10000.0, "clearcolor": "0.1 0.1 0.3",
                           "bloom": False, "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    d = np.abs(a - b)
    print('mean diff %.3f  big %.4f  max %.0f' % (d.mean(), (d.max(2) > 30).mean(), d.max()))
    Image.fromarray(np.hstack([np.asarray(we.resize((958, 525))), np.asarray(ours.resize((958, 525)))])).save('/tmp/persp_cmp.png')


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        a = sys.argv
        make(a[2], float(a[a.index('--fov') + 1]) if '--fov' in a else 50.0, a[a.index('--eye') + 1] if '--eye' in a else "0 200 1200",
             a[a.index('--center') + 1] if '--center' in a else "0 0 0")
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

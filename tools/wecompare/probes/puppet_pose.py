#!/usr/bin/env python3
"""A puppet (workshop item 3641773698, animation 295) paused on chosen frames by a script, one copy per frame, in live WE and in
this engine: bone skinning, blend with the bind pose and the mesh draw at fixed poses.

    puppet_pose.py make <outdir> [frame ...] [--layers]
    puppet_pose.py read <we frame> <ours png>
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/3641773698/scene.pkg'
FRAMES = [0, 40, 110, 200]
LAYERS = [(40, 150, 0.5, False), (40, 150, 1.0, False), (40, 150, 0.5, True), (40, 150, 0.3, True)]
SCRIPT = """'use strict';
let n = 0;
export function update(value) {
  if (++n === 3) { const l = thisLayer.getAnimationLayer(0); l.setFrame(%d); l.rate = 0; }
  return value;
}
"""


LAYER_SCRIPT = """'use strict';
let n = 0;
export function update(value) {
  if (++n === 3) {
    const a = thisLayer.getAnimationLayer(0); a.setFrame(%d); a.rate = 0;
    const b = thisLayer.createAnimationLayer({animation: 295, blend: %g, additive: %s}); b.setFrame(%d); b.rate = 0;
  }
  return value;
}
"""


def centre(i):
    return 250 + i * 470, 540


def make(out, frames, layers=False):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'models/2', 'materials/2'], check=True, stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "puppet pose", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, frame in enumerate(frames):
        x, y = centre(i)
        objects.append({"id": 17 + i, "name": "pup%d" % i, "image": "models/2.json", "origin": "%d %d 0" % (x, y), "scale": "0.5 0.5 0.5",
                        "size": "704 1344", "visible": True, "locktransforms": True, "clampuvs": True,
                        "alpha": {"value": 1.0, "script": (LAYER_SCRIPT % (LAYERS[i][0], LAYERS[i][2], 'true' if LAYERS[i][3] else 'false', LAYERS[i][1])) if layers else SCRIPT % frame,
                                  "scriptproperties": {}},
                        "animationlayers": [{"additive": False, "animation": 295, "blend": 1.0, "blendin": False, "blendout": False,
                                             "blendtime": 0.5, "id": 382 + i, "name": "anim", "rate": 1.0, "visible": True}]})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path, count=len(FRAMES)):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i in range(count):
        x, y = centre(i)
        box = (max(0, int((x - 235) * kx)), 0, int((x + 235) * kx), 1050)
        d = np.abs(a[:, box[0]:box[2]] - b[:, box[0]:box[2]])
        print('pose %d  mean diff %6.2f  big %.4f' % (i, d.mean(), (d.max(2) > 30).mean()))
    Image.fromarray(np.hstack([np.asarray(we.resize((958, 525))), np.asarray(ours.resize((958, 525)))])).save('/tmp/pose_cmp.png')


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], [int(x) for x in sys.argv[3:] if x.isdigit()] or FRAMES, '--layers' in sys.argv)
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

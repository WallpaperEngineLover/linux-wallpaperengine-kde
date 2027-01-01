#!/usr/bin/env python3
"""WE 2.9 rope UV length with `uvscrolling` and `uvsmoothing`: horizontal ropes (rate 10, lifetime 2, 200 units/s, so a
full rope has 20 particles 20 units apart) with a ramp texture (red = v, the rope's length coordinate, repeating), so the colour
along a rope reads out its v coordinate. 2.8.42 gives scrolling ropes the UV length -1 (u steps a whole repeat per segment); 2.9's rope code
(`sub_14020A5A0`) uses rate x lifetime - 1 when the rope is full (rate x lifetime <= alive count), else min(fps setting,
rate) x lifetime - 1, and with `uvsmoothing` (only without scrolling, only once the rope is full) shifts the start by
clamp(...) - 1. Rows marked "not full" have maxcount 12,
"capped" emits 40 a second and never fills (render both at 15 fps).

    rope_uv.py make <outdir>
    rope_uv.py read <we frame> <ours png>
"""
import json
import os
import struct
import sys

import numpy as np
from PIL import Image

ROWS = [
    ("plain", {}, 100),
    ("scrolling full", {"uvscrolling": True}, 100),
    ("scrolling not full", {"uvscrolling": True}, 12),
    ("smoothing full", {"uvsmoothing": True}, 100),
    ("smoothing not full", {"uvsmoothing": True}, 12),
    ("scrolling + smoothing", {"uvscrolling": True, "uvsmoothing": True}, 100),
    ("scrolling capped", {"uvscrolling": True}, 60, 40),
]
X0 = 300
Y = [930, 780, 630, 480, 330, 180, 60]


def ramp_tex():
    w, h = 16, 256
    v = np.linspace(0, 255, h)
    px = np.zeros((h, w, 4), np.uint8)
    px[..., 0] = v[:, None]
    px[..., 1] = 255 - v[:, None]
    px[..., 2] = 40
    px[..., 3] = 255
    data = px.tobytes()
    out = b'TEXV0005\0TEXI0001\0' + struct.pack('<7i', 0, 0, w, h, w, h, 0)
    return out + b'TEXB0002\0' + struct.pack('<ii', 1, 1) + struct.pack('<iiiii', w, h, 0, len(data), len(data)) + data


def make(out):
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "rope uv", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    open(out + '/materials/particle/ramp.tex', 'wb').write(ramp_tex())
    json.dump({"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericropeparticle", "textures": ["particle/ramp"]}]}, open(out + '/materials/particle/ramp.json', 'w'))
    objects = []
    for i, (label, flags, maxcount, *rate) in enumerate(ROWS):
        renderer = dict({"name": "rope", "id": 1, "subdivision": 0}, **flags)
        json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": rate[0] if rate else 10, "distancemax": "0 0 0", "distancemin": "0 0 0", "origin": "0 0 0"}],
                   "initializer": [{"name": "lifetimerandom", "min": 2, "max": 2}, {"name": "sizerandom", "min": 40, "max": 40},
                                   {"name": "colorrandom", "min": "255 255 255", "max": "255 255 255"},
                                   {"name": "velocityrandom", "min": "200 0 0", "max": "200 0 0"}],
                   "operator": [{"name": "movement", "drag": 0, "gravity": "0 0 0"}], "renderer": [renderer],
                   "material": "materials/particle/ramp.json", "maxcount": maxcount, "flags": 0, "starttime": 0},
                  open(out + '/particles/r%d.json' % i, 'w'), indent=1)
        objects.append({"id": 20 + i, "name": "r%d" % i, "particle": "particles/r%d.json" % i, "origin": "%d %d 0" % (X0, Y[i]),
                        "scale": "1 1 1", "angles": "0 0 0", "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def profile(img, y):
    row = 1058 - int(y * 1058 / 1080)
    band = img[row - 3:row + 4].mean(0)
    lit = band.max(1) > 30
    xs = np.nonzero(lit)[0]
    if len(xs) < 10:
        return None
    r = band[xs.min():xs.max() + 1, 0]
    wraps = int((np.diff(r) < -90).sum())
    return xs.min(), xs.max(), wraps, r


def read(we_path, ours_path):
    we = np.asarray(Image.open(we_path).convert('RGB').crop((4, 30, 1924, 1088))).astype(float)
    ours = np.asarray(Image.open(ours_path).convert('RGB').resize((1920, 1058))).astype(float)
    for i, (label, *_) in enumerate(ROWS):
        a, b = profile(we, Y[i]), profile(ours, Y[i])
        if a is None or b is None:
            print('%-22s WE %s ours %s' % (label, 'missing' if a is None else 'ok', 'missing' if b is None else 'ok'))
            continue
        print('%-22s WE x %4d..%4d wraps %2d  ours x %4d..%4d wraps %2d  red start/mid/end WE %3.0f %3.0f %3.0f ours %3.0f %3.0f %3.0f'
              % (label, a[0], a[1], a[2], b[0], b[1], b[2], a[3][0], a[3][len(a[3]) // 2], a[3][-1], b[3][0], b[3][len(b[3]) // 2], b[3][-1]))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)

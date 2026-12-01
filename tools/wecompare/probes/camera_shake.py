#!/usr/bin/env python3
"""Camera shake (general camerashake / amplitude / roughness / speed) in live WE and in this engine: one image layer in an
orthographic scene, the shake moves the picture by a time driven offset. The clock is not controllable, so the offset of each
frame is measured (centroid of the layer against the same scene without shake) and fitted to WE's formula
(sub_140199580: T = speed^2 * scene clock, offset = amp * 0.1 * 0.1 * height * (cos T, sin 1.333 T), a roughness r != 1 and
> 0.001 raises the length to r^3): one start clock and one rate (about 1.0 = real time) fitting all frames with a residual of the pixel rounding says the formula is the one WE runs. Result 2026-11-15: 0.3 to 1.0 px rms for roughness 1, 0.5 and 2 (offsets up to 94 px).

    camera_shake.py make <outdir> <speed> <amplitude> <roughness> [noshake]
    camera_shake.py fit <ref frame> <dir of WE frames> <speed> <amplitude> <roughness>   (FRAMES=10 INTERVAL=0.5 SETTLE=0 render_we.py)
"""
import json
import math
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'


def make(out, speed, amp, rough, noshake=False):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "camera shake", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    obj = {"id": 10, "name": "c", "image": "models/centurion 1080p.json", "origin": "1920 1080 0", "size": "1400 800", "alpha": 1.0,
           "color": "1 1 1", "visible": True}
    general = {"orthogonalprojection": {"width": 3840, "height": 2160}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
               "cameraparallax": False, "camerashake": not noshake, "camerashakeamplitude": amp, "camerashakeroughness": rough,
               "camerashakespeed": speed}
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"}, "general": general, "objects": [obj]},
              open(out + '/scene.json', 'w'), indent=1)


def load(path):
    im = Image.open(path).convert('RGB')
    if im.height > 1050:
        im = im.crop((4, 30, im.width, im.height))
    return np.asarray(im.crop((0, 0, 1916, 1050))).astype(float)


def centroid(img, bg):
    mass = np.abs(img - bg).sum(2)
    mass[mass < 20] = 0
    ys, xs = np.mgrid[0:mass.shape[0], 0:mass.shape[1]]
    return (mass * xs).sum() / mass.sum(), (mass * ys).sum() / mass.sum()


def model(clock, speed, amp, rough, height=2160):
    t = speed * speed * clock
    v = np.array([math.cos(t), math.sin(t * 1.333)])
    r = rough ** 3
    if r > 0.001 and abs(r - 1.0) > 1e-6:
        length = np.linalg.norm(v)
        if length > 0:
            v = v * (length ** r) / length
    return v * amp * 0.1 * height * 0.1


def fit_series(ref, frames, speed, amp, rough, scale=0.5, first=1):
    """frames = WE frames named f<nn>_<seconds>.png of one run; one start clock and one rate for all of them (a free clock per
    frame fits anything, the offsets fill a disc). scale = window px per scene unit (3840 wide scene in a 1920 window: 0.5)."""
    import re
    a = load(ref)
    bg = a[2, 2]
    c0 = centroid(a, bg)
    ts, meas = [], []
    for f in sorted(frames)[first:]:
        c = centroid(load(f), bg)
        ts.append(float(re.search(r'_([0-9.]+)\.png', f).group(1).rstrip('.')))
        meas.append([c[0] - c0[0], c[1] - c0[1]])
    ts, meas = np.array(ts), np.array(meas)
    best = None
    for k in np.arange(0.9, 1.1, 0.005):
        for c in np.arange(0, 60, 0.02):
            e = math.sqrt(np.mean([np.sum((model(c + k * t, speed, amp, rough) * np.array([-1, 1]) * scale - m) ** 2) for t, m in zip(ts, meas)]))
            if best is None or e < best[0]:
                best = (e, c, k)
    return best


if __name__ == '__main__':
    import glob
    if sys.argv[1] == 'make':
        make(sys.argv[2], float(sys.argv[3]), float(sys.argv[4]), float(sys.argv[5]), len(sys.argv) > 6)
    else:
        b = fit_series(sys.argv[2], glob.glob(sys.argv[3] + '/f*.png'), float(sys.argv[4]), float(sys.argv[5]), float(sys.argv[6]))
        print('rms residual %.2f px, start clock %.2f s, rate %.3f' % b)

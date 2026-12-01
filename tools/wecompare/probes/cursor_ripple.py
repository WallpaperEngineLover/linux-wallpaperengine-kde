#!/usr/bin/env python3
"""The cursorripple effect (g_Frametime scales its wave speed and decay) in live WE and in this engine.

    cursor_ripple.py make <outdir>     writes the scene: one full size high detail layer with effects/cursorripple
    cursor_ripple.py plan we|ours      the pointer path: `wine/we_cursor.sh`'s argument, or LWE_HEADLESS_CURSOR_PATH
    cursor_ripple.py read <png> <rest png> [--we]   mean difference of the frame from the frame without a pointer, per ring

A pointer drawn across the layer in a quarter of a second leaves waves that spread and fade; the wave's speed and decay are
`g_RippleSpeed * min(1/30, g_Frametime)` and `g_Frametime / 0.02` in the effect's shaders, so an engine that never sets
g_Frametime (this one until 2026-11-12) shows a frozen, wrong wave. The rest frame comes from a second run without a
pointer path.
"""
import json
import os
import sys

import numpy as np
from PIL import Image


def make(out):
    for d in ('materials', 'models'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "cursor ripple", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    json.dump({"passes": [{"shader": "genericimage2", "blending": "normal", "cullmode": "nocull",
                           "depthtest": "disabled", "depthwrite": "disabled", "textures": ["pattern/voronoi"]}]},
              open(out + '/materials/voronoi.json', 'w'), indent=1)
    json.dump({"material": "materials/voronoi.json", "autosize": False}, open(out + '/models/voronoi.json', 'w'))
    objects = [{"id": 10, "name": "ripple", "image": "models/voronoi.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "1 1 1", "alpha": 1.0, "visible": True,
                "effects": [{"file": "effects/cursorripple/effect.json", "id": 100, "name": "ripple", "visible": True,
                             "passes": [{}]}]}]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


POINTS = [(0.25, 0.5), (0.35, 0.5), (0.45, 0.5), (0.55, 0.5), (0.65, 0.5), (0.75, 0.5)]


def plan(kind):
    if kind == 'we':
        return ' '.join('%d,%d' % (4 + fx * 1916, 30 + fy * 1050) for fx, fy in POINTS)
    return ';'.join('%.2f:%.5f,%.5f' % (0.05 * i, fx, 1 - fy) for i, (fx, fy) in enumerate(POINTS))


def read(path, rest, we):
    def load(p, crop):
        image = Image.open(p).convert('L')
        if crop:
            image = image.crop((4, 30, image.width, image.height))
        return np.asarray(image).astype(np.float32)
    a, b = load(path, we), load(rest, we)
    h, w = a.shape
    d = np.abs(a - b)
    ys, xs = np.mgrid[0:h, 0:w]
    r = np.hypot((xs - 0.5 * w) / w, (ys - 0.5 * h) / h)
    for lo, hi in ((0, 0.1), (0.1, 0.2), (0.2, 0.3), (0.3, 0.5), (0.5, 2)):
        m = (r >= lo) & (r < hi)
        print('ring %.1f-%.1f  mean difference %.3f' % (lo, hi, d[m].mean()))
    print('whole frame %.3f' % d.mean())


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'plan':
        print(plan(sys.argv[2]))
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

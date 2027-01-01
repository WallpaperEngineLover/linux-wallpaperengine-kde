#!/usr/bin/env python3
"""Every material "blending" value WE 2.9 knows (normal, translucent, additive, alphatocoverage and the ten 2.9 added)
on a tile over Knight's background, for live WE 2.9 and this engine; `expect` prints what each mode's D3D11 blend desc
(wallpaper64 2.9.23 sub_140327FF0) gives for the tile colour over the picture, to check ours without WE.

    material_blending.py make <outdir> [--a2c]   --a2c: every tile alphatocoverage, alpha A2C_ALPHAS[tile]
    material_blending.py a2c <we frame> <ours png>   per --a2c tile: how many pixels of each 2x2 cell take the tile colour
    material_blending.py read <we frame> <ours png>     per tile mean difference
    material_blending.py expect <background png> <ours png>     per tile difference to the blend math, the background
        rendered from a copy made with `make <dir> --no-tiles`
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
MODES = ['normal', 'translucent', 'additive', 'alphatocoverage', 'screen', 'multiply', 'subtractive', 'exclusion',
         'lighten', 'darken', 'modulate2x', 'negativetint', 'inversemultiply', 'modulatedadditive']
COLS = 7
COLOR = (0.85, 0.45, 0.2)
ALPHA = 0.8
A2C_ALPHAS = [0.05, 0.1, 0.2, 0.24, 0.26, 0.3, 0.4, 0.49, 0.51, 0.6, 0.74, 0.76, 0.9, 0.99]


def centre(i):
    return 160 + (i % COLS) * 260, 760 - (i // COLS) * 420


def make(out, tiles=True, a2c=False):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "material blending", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    os.makedirs(out + '/models', exist_ok=True)
    os.makedirs(out + '/materials', exist_ok=True)
    objects = [{"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True}]
    for index, mode in enumerate(MODES):
        alpha = ALPHA
        if a2c:
            mode, alpha = 'alphatocoverage', A2C_ALPHAS[index]
        json.dump({"autosize": False, "material": "materials/tile_%s.json" % mode}, open(out + '/models/tile_%s.json' % mode, 'w'))
        json.dump({"passes": [{"blending": mode, "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                               "shader": "genericimage2", "combos": {"version": 2}, "textures": ["util/white"]}]},
                  open(out + '/materials/tile_%s.json' % mode, 'w'))
        x, y = centre(index)
        objects.append({"id": 100 + index, "name": mode, "image": "models/tile_%s.json" % mode, "origin": "%d %d 0" % (x, y),
                        "size": "200 360", "color": "%g %g %g" % COLOR, "alpha": alpha, "visible": tiles})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def tile_box(index, kx=1.0, ky=1.0):
    x, y = centre(index)
    return int((x - 80) * kx), int((x + 80) * kx), int((1080 - y - 150) * ky), int((1080 - y + 150) * ky)


def blend(mode, dst):
    s, a = np.array(COLOR), ALPHA
    one = np.ones(3)
    table = {
        'normal': (s, 0, 'add'), 'alphatocoverage': (s, 0, 'add'),
        'translucent': (s * a, dst * (1 - a), 'add'), 'additive': (s * a, dst, 'add'),
        'screen': (s, dst * (one - s), 'add'), 'multiply': (s * dst, dst * (1 - a), 'add'),
        'subtractive': (s * a, dst, 'revsub'), 'exclusion': (s * (one - dst), dst * (one - s), 'add'),
        'lighten': (s, dst, 'max'), 'darken': (s, dst, 'min'), 'modulate2x': (s * dst, dst * s, 'add'),
        'negativetint': (s * (one - dst), dst * (1 - a), 'add'), 'inversemultiply': (0 * s, dst * (one - s), 'add'),
        'modulatedadditive': (s * dst, dst, 'add'),
    }
    src, dpart, op = table[mode]
    if op == 'max':
        return np.maximum(s, dst)
    if op == 'min':
        return np.minimum(s, dst)
    if op == 'revsub':
        return np.clip(dpart - src, 0, 1)
    return np.clip(src + dpart, 0, 1)


def expect(bg_path, ours_path):
    bg = np.asarray(Image.open(bg_path).convert('RGB').resize((1920, 1080))).astype(float) / 255
    ours = np.asarray(Image.open(ours_path).convert('RGB').resize((1920, 1080))).astype(float) / 255
    for index, mode in enumerate(MODES):
        x0, x1, y0, y1 = tile_box(index)
        got = ours[y0:y1, x0:x1].mean((0, 1))
        want = np.array([blend(mode, px) for px in bg[y0:y1, x0:x1].reshape(-1, 3)]).mean(0)
        print('mode %-18s ours %s  expect %s  diff %.1f' % (mode, (got * 255).round(0), (want * 255).round(0),
                                                           np.abs(want - got).mean() * 255))


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for index, mode in enumerate(MODES):
        x0, x1, y0, y1 = tile_box(index, kx, ky)
        d = np.abs(a[y0:y1, x0:x1] - b[y0:y1, x0:x1])
        print('mode %-18s mean diff %6.2f  WE %s  ours %s' % (mode, d.mean(), a[y0:y1, x0:x1].mean((0, 1)).round(0),
                                                              b[y0:y1, x0:x1].mean((0, 1)).round(0)))


def a2c(we, ours):
    """per tile and frame: the share of the tile's pixels drawn in the tile colour (red channel near 0.85) at each of
    the four places of a 2x2 cell (rows top first)"""
    frames = [np.asarray(Image.open(we).convert('RGB').crop((4, 30, 1924, 1088))).astype(int),
              np.asarray(Image.open(ours).convert('RGB')).astype(int)]
    for index, alpha in enumerate(A2C_ALPHAS):
        x0, x1, y0, y1 = tile_box(index)
        cells = []
        for frame in frames:
            hit = np.abs(frame[y0:y1, x0:x1, 0] - round(COLOR[0] * 255)) <= 2
            cells.append(' '.join('%.2f' % hit[r::2, c::2].mean() for r in (0, 1) for c in (0, 1)))
        print('alpha %.2f  we %s  ours %s' % (alpha, cells[0], cells[1]))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], '--no-tiles' not in sys.argv, '--a2c' in sys.argv)
    elif len(sys.argv) >= 4 and sys.argv[1] == 'a2c':
        a2c(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'expect':
        expect(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)

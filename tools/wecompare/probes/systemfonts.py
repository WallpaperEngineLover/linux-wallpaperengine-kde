#!/usr/bin/env python3
"""How the `systemfont_*` families (Windows fonts) come out in real Wallpaper Engine on Windows and in this engine, whose
fallbacks are the closest fontconfig matches (Liberation Sans for Arial, DejaVu Sans Mono or Inconsolata for Consolas ...).

    systemfonts.py make <outdir>       writes the scene: one white text per family on black, 100 scene units apart
    systemfonts.py read <png>          prints each text's ink box (px), its width/height ratio and its width relative to the first

The scene is shown at different scales (the Windows VM's WE window is 1284x781 for a 1920x1080 scene), so only ratios are
compared: width/height of the ink box and width relative to the first text. Capture WE with `winvm/scene_shot.sh <outdir> <png>`
and this engine with `tools/headless_render.sh` (Linux has no Windows fonts, so every row is a fallback there).
"""
import json
import os
import sys

import numpy as np
from PIL import Image

FAMILIES = ['arial', 'calibri', 'cambria', 'comicsans', 'consolas', 'sansserif', 'segoe', 'verdana']
TEXT = 'Hamburgefonstiv 0123 gjpq'


def make(out):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "system fonts", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True}]
    for i, family in enumerate(FAMILIES):
        objects.append({"id": 10 + i, "name": family, "origin": "960 %d 0" % (1000 - i * 100), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": TEXT, "font": "systemfont_" + family,
                        "pointsize": 10.0, "color": "1 1 1", "alpha": 1.0, "padding": 0, "size": "800 80",
                        "horizontalalign": "center", "verticalalign": "center", "anchor": "none"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


def read(path):
    image = np.asarray(Image.open(path).convert('L')).astype(float)
    ink = image > 128
    rows = ink.any(axis=1)
    groups, start = [], None
    for y, on in enumerate(rows):
        if on and start is None:
            start = y
        elif not on and start is not None:
            groups.append((start, y))
            start = None
    # a descender-less gap inside one text is not expected at this spacing: merge runs closer than 6 px
    merged = []
    for g in groups:
        if merged and g[0] - merged[-1][1] < 6:
            merged[-1] = (merged[-1][0], g[1])
        else:
            merged.append(g)
    boxes = []
    for y0, y1 in merged:
        columns = np.where(ink[y0:y1].any(axis=0))[0]
        boxes.append((columns[0], columns[-1], y0, y1))
    base = (boxes[0][1] - boxes[0][0]) if boxes else 1
    for i, (x0, x1, y0, y1) in enumerate(boxes[:len(FAMILIES)]):
        w, h = x1 - x0 + 1, y1 - y0
        print('%-10s box %4dx%-3d  w/h %.2f  width vs first %.3f' % (FAMILIES[i], w, h, w / h, w / base))
    if len(boxes) != len(FAMILIES):
        print('found %d text rows, expected %d' % (len(boxes), len(FAMILIES)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        sys.exit(__doc__)

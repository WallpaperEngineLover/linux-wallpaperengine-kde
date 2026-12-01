#!/usr/bin/env python3
"""A grid of text layers with one property each (the opaque background is left out: its quad uses the flat shader, which live WE under Wine does not draw, like solid layers; alignment, padding, wrapping, rows and ellipsis, block alignment, background,
outline, drop shadow, blur, alpha, brightness, rotation, scale, spacing...) in live WE and in this engine.

    text_grid.py make <outdir>
    text_grid.py read <we frame> <ours png> [--write <dir>]    per tile mean difference (and side by side crops)
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

A = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
LONG = "The quick brown fox jumps over the lazy dog and keeps running far away"
CELLS = [
    ("base", {}),
    ("right bottom", {"horizontalalign": "right", "verticalalign": "bottom"}),
    ("center center", {"horizontalalign": "center", "verticalalign": "center"}),
    ("padding 20", {"padding": 20}),
    ("pointsize 40", {"pointsize": 40.0}),
    ("maxwidth 150", {"maxwidth": 150, "text": LONG}),
    ("maxrows 2", {"maxwidth": 150, "text": LONG, "limitrows": True, "maxrows": 2}),
    ("ellipsis", {"maxwidth": 150, "text": LONG, "limitrows": True, "maxrows": 2, "limituseellipsis": True}),
    ("blockalign", {"maxwidth": 150, "text": LONG, "blockalign": True}),
    ("no background", {}),
    ("outline", {"msdf": True, "outline": True, "outlinethickness": 6.0, "outlinecolor": "0 0.6 1"}),
    ("dropshadow", {"msdf": True, "dropshadow": True, "dropshadowsize": 6.0, "dropshadowoffset": "5 5", "dropshadowopacity": 1.0,
                    "dropshadowcolor": "1 0 0"}),
    ("blur", {"msdf": True, "blur": True, "blursize": 8.0}),
    ("alpha brightness", {"alpha": 0.5, "brightness": 2.0}),
    ("color", {"color": "1 0.5 0"}),
    ("blend mode 9", {"colorBlendMode": 9}),
    ("angles 15", {"angles": "0 0 15"}),
    ("scale 1.5", {"scale": "1.5 1.5 1"}),
    ("small long", {"pointsize": 12.0, "maxwidth": 400, "text": LONG + " " + LONG}),
    ("newline", {"text": "line one\nline two\nline three"}),
    ("overflow", {"size": "120 40", "pointsize": 30.0}),
    ("right wrap", {"maxwidth": 200, "text": LONG, "horizontalalign": "right"}),
    ("center wrap", {"maxwidth": 200, "text": LONG, "horizontalalign": "center"}),
    ("mono", {"font": "fonts/mono.ttf"}),
]
BG_CELLS = [
    ("bg flag only", {"opaquebackground": True}),
    ("bg color", {"opaquebackground": True, "backgroundcolor": "0.8 0.1 0.1"}),
    ("bg color msdf", {"opaquebackground": True, "backgroundcolor": "0.8 0.1 0.1", "msdf": True}),
    ("bg padding", {"opaquebackground": True, "backgroundcolor": "0.8 0.1 0.1", "padding": 10}),
    ("bg brightness 2", {"opaquebackground": True, "backgroundcolor": "0.8 0.1 0.1", "backgroundbrightness": 2.0}),
    ("bg alpha .5", {"opaquebackground": True, "backgroundcolor": "0.8 0.1 0.1", "alpha": 0.5}),
    ("bg wrap", {"opaquebackground": True, "backgroundcolor": "0.8 0.1 0.1", "maxwidth": 150, "text": LONG}),
    ("bg no flag color", {"backgroundcolor": "0.8 0.1 0.1"}),
]
if '--bg' in sys.argv:
    CELLS = BG_CELLS
COLS = 4


def centre(i):
    return 250 + (i % COLS) * 470, 940 - (i // COLS) * 170


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    shutil.copy(A + '/fonts/NotoSans-Regular.ttf', out + '/fonts/test.ttf')
    shutil.copy(A + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "text grid", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    base = {"scale": "1 1 1", "angles": "0 0 0", "visible": True, "font": "fonts/test.ttf", "pointsize": 22.0, "color": "1 1 1",
            "alpha": 1.0, "padding": 0, "size": "400 140", "horizontalalign": "left", "verticalalign": "top", "text": "Hello World gjpqy 0123"}
    objects = []
    for i, (label, extra) in enumerate(CELLS):
        x, y = centre(i)
        objects.append(dict(base, id=10 + i, name="c%d" % i, origin="%d %d 0" % (x, y), **extra))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path, write=None):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, (label, _) in enumerate(CELLS):
        x, y = centre(i)
        box = (max(0, int((x - 225) * kx)), max(0, int((1080 - y - 80) * ky)), int((x + 225) * kx), int((1080 - y + 80) * ky))
        d = np.abs(a[box[1]:box[3], box[0]:box[2]] - b[box[1]:box[3], box[0]:box[2]])
        print('%2d %-14s mean diff %6.2f  big %.4f' % (i, label, d.mean(), (d.max(2) > 40).mean()))
        if write and d.mean() > 0.3:
            w, h = box[2] - box[0], box[3] - box[1]
            im = Image.new('RGB', (w, h * 2 + 4), (90, 0, 0))
            im.paste(we.crop(box), (0, 0))
            im.paste(ours.crop(box), (0, h + 4))
            im.save('%s/cell_%02d.png' % (write, i))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3], sys.argv[sys.argv.index('--write') + 1] if '--write' in sys.argv else None)
    else:
        sys.exit(__doc__)

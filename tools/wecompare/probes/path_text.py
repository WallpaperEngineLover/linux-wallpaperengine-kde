#!/usr/bin/env python3
"""WE 2.9 text along a path (pathdeformmode 3 glyph by glyph, 4 word by word): closed and open paths, upright glyphs
(pathdeformalign off), two lines with the vertical alignments, an end that runs off the path, a text with an effect
(drawn through its buffer), for live WE 2.9 (WE_INSTALL=we29) and this engine. `read` prints the mean difference per
case.

    path_text.py make <outdir>
    path_text.py read <we frame> <ours png>
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

WAVE = [(0, 0), (150, 120), (300, 0), (450, 120)]
SQUARE = [(0, 0), (300, 0), (300, 250), (0, 250)]
TEXT = "Wallpaper Engine on a path"
# id, points, closed, dx, dy (scene space, y up), text settings
CASES = [
    (60, SQUARE, True, 150, 650, dict(pathdeformmode=3, pathdeformprogress=0.25)),
    (61, WAVE, False, 740, 700, dict(pathdeformmode=4, pathdeformprogress=0.5)),
    (62, WAVE, False, 1380, 700, dict(pathdeformmode=3, pathdeformalign=False, pathdeformprogress=0.3)),
    (63, WAVE, False, 100, 150, dict(pathdeformmode=3, text="Two lines\nof path text", verticalalign="top")),
    (64, WAVE, False, 740, 150, dict(pathdeformmode=3, verticalalign="bottom", pathdeformprogress=0.9,
                                     pathdeformalignend=False)),
    (65, WAVE, False, 1380, 150, dict(pathdeformmode=4, pathdeformprogress=0.0, alpha=0.5, effects=[
        {"file": "effects/opacity/effect.json", "id": 900, "name": "", "passes": [{"constantshadervalues": {"alpha": 0.5}}]}])),
]
# x0, y0, x1, y1 in the 1920 x 1058 frame
REGIONS = {'60 closed': (0, 0, 640, 529), '61 words': (640, 0, 1280, 529), '62 upright': (1280, 0, 1920, 529),
           '63 two lines': (0, 529, 640, 1058), '64 runs off': (640, 529, 1280, 1058),
           '65 effect': (1280, 529, 1920, 1058)}


def make(out):
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    os.makedirs(out + '/fonts', exist_ok=True)
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    objects = []
    for pid, points, closed, dx, dy, settings in CASES:
        objects.append({"id": pid, "name": "p%d" % pid, "origin": "0 0 0", "visible": True,
                        "path": {"closed": closed,
                                 "points": [{"position": "%g %g 0" % (x + dx, y + dy), "mode": 0} for x, y in points]}})
        text = {"id": pid + 100, "name": "t%d" % pid, "origin": "0 0 0", "visible": True, "text": TEXT,
                "font": "fonts/mono.ttf", "pointsize": 14.0, "color": "1 1 1", "horizontalalign": "center",
                "verticalalign": "center", "padding": "16 16", "size": "400 100", "pathdeform": True,
                "pathdeformsource": pid}
        text.update(settings)
        objects.append(text)
    json.dump({"file": "scene.json", "type": "scene", "title": "path text"}, open(out + '/project.json', 'w'))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = np.asarray(Image.open(we_path).convert('RGB').crop((4, 30, 1924, 1088))).astype(float)
    ours = np.asarray(Image.open(ours_path).convert('RGB').resize((1920, 1058))).astype(float)
    d = np.abs(we - ours).max(axis=2)
    print('whole mean %.2f' % np.abs(we - ours).mean())
    for name, (x0, y0, x1, y1) in REGIONS.items():
        region = d[y0:y1, x0:x1]
        lit_we = (we[y0:y1, x0:x1].max(axis=2) > 64).sum()
        lit_ours = (ours[y0:y1, x0:x1].max(axis=2) > 64).sum()
        print('%-13s mean %.2f  >48: %6d  lit we %6d ours %6d' % (name, region.mean(), (region > 48).sum(), lit_we, lit_ours))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

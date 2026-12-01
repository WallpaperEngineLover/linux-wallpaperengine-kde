#!/usr/bin/env python3
"""What a text layer does with a horizontalalign / verticalalign string it does not know (wallpaper64 2.8.42: the
property setters sub_14025A880 / sub_14025A9E0 look the string up in a table and take the table's first entry when
nothing matches: left for horizontalalign, center for verticalalign).

    text_enum_fallback.py make <out dir>          writes the scene
    text_enum_fallback.py read <png> [label]      prints where each text sits (the picture is 1920x1080 or scaled)

Rows 1..6 are horizontalalign "left", "center", "right", "middle", "Center", "" (text "WWWWWWWW" at x 960, one row each),
columns of the lower half are verticalalign "top", "center", "bottom", "middle", "Top", "" (text "W" at y 300).
"""
import json
import os
import shutil
import sys

A = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
HVALUES = ['left', 'center', 'right', 'middle', 'Center', '']
VVALUES = ['top', 'center', 'bottom', 'middle', 'Top', '']


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    shutil.copy(A + '/fonts/NotoSans-Regular.ttf', out + '/fonts/test.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "text enum fallback", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objs = [{"id": 1, "name": "bg", "origin": "960 540 0", "scale": "1 1 1", "angles": "0 0 0", "visible": True,
             "image": "models/util/solidlayer.json", "size": "1920 1080", "color": "0 0 0", "alpha": 1.0}]
    base = {"scale": "1 1 1", "angles": "0 0 0", "visible": True, "font": "fonts/test.ttf", "pointsize": 20.0,
            "color": "1 1 1", "alpha": 1.0, "padding": 0, "size": "400 100", "anchor": "none"}
    for i, value in enumerate(HVALUES):
        objs.append(dict(base, id=10 + i, name='h%d' % i, origin="960 %d 0" % (1000 - i * 70), text="WWWWWWWW",
                         horizontalalign=value, verticalalign="center"))
    for i, value in enumerate(VVALUES):
        objs.append(dict(base, id=30 + i, name='v%d' % i, origin="%d 300 0" % (200 + i * 280), text="W",
                         horizontalalign="center", verticalalign=value))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objs},
              open(out + '/scene.json', 'w'), indent=1)


def read(path):
    import numpy as np
    from PIL import Image
    image = np.asarray(Image.open(path).convert('L')).astype(float)
    height, width = image.shape
    sx, sy = width / 1920, height / 1080
    for i, value in enumerate(HVALUES):
        y = int((1080 - (1000 - i * 70)) * sy)
        band = image[max(0, y - int(30 * sy)):y + int(30 * sy)] > 128
        columns = np.where(band.any(axis=0))[0]
        if len(columns):
            print('horizontalalign %-9r x %.0f..%.0f (origin 960)' % (value, columns[0] / sx, columns[-1] / sx))
        else:
            print('horizontalalign %-9r nothing drawn' % (value,))
    for i, value in enumerate(VVALUES):
        x = int((200 + i * 280) * sx)
        band = image[:, max(0, x - int(60 * sx)):x + int(60 * sx)] > 128
        band[:int(500 * sy)] = False
        rows = np.where(band.any(axis=1))[0]
        if len(rows):
            print('verticalalign   %-9r y from top %.0f..%.0f (origin y 780 from top)' % (value, rows[0] / sy, rows[-1] / sy))
        else:
            print('verticalalign   %-9r nothing drawn' % (value,))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        sys.exit(__doc__)

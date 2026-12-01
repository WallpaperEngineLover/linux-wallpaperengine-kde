#!/usr/bin/env python3
"""Where a child of a scaled group (an object with no image) lands, in live WE and in this engine.

    group_scale.py make <outroot>      one scene per case: <outroot>/gs_NN
    group_scale.py read <dir with gs_NN frame dirs or gs_NN.png> [--we]   prints the text's centre per case

The group sits at 960 540, the child is a white text at an offset from it. 3509578940's HUD group has scale 1.125 and WE
draws none of its text children, this engine draws them where the offset puts them.
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

CASES = [
    ('scale 1, child +300 +200', '1 1 1', '0 0 0', '300 200 0', '1 1 1'),
    ('scale 1.125', '1.125 1.125 1', '0 0 0', '300 200 0', '1 1 1'),
    ('scale 2', '2 2 1', '0 0 0', '300 200 0', '1 1 1'),
    ('scale 2, child scale 0.5', '2 2 1', '0 0 0', '300 200 0', '0.5 0.5 1'),
    ('scale 1, child -500 +400', '1 1 1', '0 0 0', '-500 400 0', '1 1 1'),
    ('scale 1.125, child -500 +400', '1.125 1.125 1', '0 0 0', '-500 400 0', '1 1 1'),
    ('scale 0.5', '0.5 0.5 1', '0 0 0', '300 200 0', '1 1 1'),
    ('angles z 90, scale 1', '1 1 1', '0 0 90', '300 200 0', '1 1 1'),
]


def make(root):
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    for i, (_, scale, angles, origin, cscale) in enumerate(CASES):
        out = '%s/gs_%02d' % (root, i)
        os.makedirs(out + '/fonts', exist_ok=True)
        shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
        json.dump({"file": "scene.json", "type": "scene", "title": "group scale", "general": {"properties": {}}},
                  open(out + '/project.json', 'w'))
        group = {"id": 1, "name": "g", "origin": "960 540 0", "scale": scale, "angles": angles, "visible": True}
        text = {"id": 2, "name": "t", "parent": 1, "origin": origin, "scale": cscale, "visible": True, "text": "WWWW",
                "font": "fonts/mono.ttf", "pointsize": 60.0, "color": "1 1 1", "alpha": 1.0,
                "horizontalalign": "center", "verticalalign": "center", "padding": 0, "size": "400 120"}
        json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                   "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                               "bloom": False, "cameraparallax": False},
                   "objects": [group, text]}, open(out + '/scene.json', 'w'), indent=1)


def last_frame(path):
    if os.path.isfile(path + '.png'):
        return path + '.png'
    if os.path.isdir(path):
        frames = sorted(f for f in os.listdir(path) if f.endswith('.png') and f.startswith('f'))
        if frames:
            return path + '/' + frames[-1]
    return None


def read(root, we):
    for i, case in enumerate(CASES):
        path = last_frame('%s/gs_%02d' % (root, i))
        if path is None:
            print('%-32s missing' % case[0])
            continue
        image = Image.open(path).convert('RGB')
        if we:
            image = image.crop((4, 30, image.width, image.height))
        mask = np.asarray(image).astype(np.float32).sum(axis=2) > 200
        if not mask.any():
            print('%-32s gone' % case[0])
            continue
        ys, xs = np.nonzero(mask)
        print('%-32s centre %6.0f %6.0f  width %5d height %4d' % (case[0], (xs.min() + xs.max()) / 2,
                                                                   (ys.min() + ys.max()) / 2, xs.max() - xs.min(),
                                                                   ys.max() - ys.min()))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        print(__doc__)

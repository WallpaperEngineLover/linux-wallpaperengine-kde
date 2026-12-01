#!/usr/bin/env python3
"""A numeric property (a text layer's alpha) bound to a BOOL user property: which value does the layer get?

    bool_numeric_binding.py make <outroot>      one scene per case: <outroot>/bn_NN
    bool_numeric_binding.py read <dir with bn_NN frame dirs or bn_NN.png> [--we]   prints the text's brightest pixel per case

3292370168 binds the `count` of its particles (instanceoverride, `{"user": "newproperty36", "value": 1.0}`) to a bool property that is
false: live WE (Windows VM) draws them, this engine read false as 0 and drew nothing. Brightest pixel of the white text: 255 alpha 1,
89 alpha 0.35, 0 nothing.
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

CASES = [
    ('false, fallback 1.0', False, 1.0),
    ('true, fallback 1.0', True, 1.0),
    ('false, fallback 0.35', False, 0.35),
    ('true, fallback 0.35', True, 0.35),
]


def make(root):
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    for i, (_, flag, fallback) in enumerate(CASES):
        out = '%s/bn_%02d' % (root, i)
        os.makedirs(out + '/fonts', exist_ok=True)
        shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
        props = {"flag": {"type": "bool", "text": "flag", "value": flag, "order": 0, "index": 0}}
        json.dump({"file": "scene.json", "type": "scene", "title": "bool numeric binding", "general": {"properties": props}},
                  open(out + '/project.json', 'w'))
        text = {"id": 10, "name": "t", "origin": "960 540 0", "visible": True, "text": "WWWW", "font": "fonts/mono.ttf",
                "pointsize": 140.0, "color": "1 1 1", "alpha": {"user": "flag", "value": fallback}, "horizontalalign": "center",
                "verticalalign": "center", "padding": 0, "size": "800 300"}
        json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                   "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                               "bloom": False, "cameraparallax": False},
                   "objects": [text]}, open(out + '/scene.json', 'w'), indent=1)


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
        path = last_frame('%s/bn_%02d' % (root, i))
        if path is None:
            print('%-24s missing' % case[0])
            continue
        image = Image.open(path).convert('RGB')
        if we:
            image = image.crop((4, 30, image.width, image.height))
        grey = np.asarray(image).astype(np.float32).max(axis=2)
        print('%-24s brightest %5.1f' % (case[0], grey.max()))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        print(__doc__)

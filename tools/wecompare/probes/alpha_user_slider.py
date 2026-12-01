#!/usr/bin/env python3
"""A text layer's alpha bound to a user slider property, with and without `condition` / `fraction` keys.

    alpha_user_slider.py make <outroot>      one scene per case: <outroot>/au_NN
    alpha_user_slider.py read <dir with au_NN frame dirs or au_NN.png> [--we]   prints the text's brightest pixel per case

3509578940 binds the alpha of its shadow bars to a slider (`condition: xj.value`, `fraction: true`, value 0.35) and live WE
draws nothing for them, while the same alpha written as a constant is drawn.
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

SLIDER = {"type": "slider", "text": "s", "value": 0.35, "min": 0, "max": 1, "order": 1, "index": 1}
CASES = [
    ('constant 0.35', {}, False),
    ('bound, plain slider', {}, True),
    ('bound, condition b.value', {"condition": "b.value"}, True),
    ('bound, fraction', {"fraction": True, "step": 0.01, "precision": 3}, True),
    ('bound, condition + fraction', {"condition": "b.value", "fraction": True, "step": 0.01, "precision": 3}, True),
    ('bound, condition on false bool', {"condition": "c.value"}, True),
]


def make(root):
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    for i, (_, extra, bound) in enumerate(CASES):
        out = '%s/au_%02d' % (root, i)
        os.makedirs(out + '/fonts', exist_ok=True)
        shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
        props = {"b": {"type": "bool", "text": "b", "value": True, "order": 0, "index": 0},
                 "c": {"type": "bool", "text": "c", "value": False, "order": 2, "index": 2},
                 "s": dict(SLIDER, **extra)}
        json.dump({"file": "scene.json", "type": "scene", "title": "alpha user slider", "general": {"properties": props}},
                  open(out + '/project.json', 'w'))
        alpha = {"user": "s", "value": 0.35} if bound else 0.35
        text = {"id": 10, "name": "t", "origin": "960 540 0", "visible": True, "text": "WWWW", "font": "fonts/mono.ttf",
                "pointsize": 140.0, "color": "1 1 1", "alpha": alpha, "horizontalalign": "center",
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
        path = last_frame('%s/au_%02d' % (root, i))
        if path is None:
            print('%-34s missing' % case[0])
            continue
        image = Image.open(path).convert('RGB')
        if we:
            image = image.crop((4, 30, image.width, image.height))
        grey = np.asarray(image).astype(np.float32).max(axis=2)
        print('%-34s brightest %5.1f' % (case[0], grey.max()))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        print(__doc__)

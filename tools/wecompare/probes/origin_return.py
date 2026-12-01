#!/usr/bin/env python3
"""What an origin script's return value does to a layer: a plain {x, y, z} object, an array, a scalar, a string, a Vec.

    origin_return.py make <outroot>      one scene per case: <outroot>/or_NN
    origin_return.py read <dir with or_NN frame dirs or or_NN.png> [--we]   prints where the text lands per case

The layer is a text (WE does not draw solid layers in loose scenes), white on black, its static origin is 960 540. Every
case's update() returns the expression below. 3509578940's camera group returns {x, y, z} and WE does not draw its children.
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

CASES = [
    ('none', None),
    ('new Vec3(1300, 300, 0)', 'new Vec3(1300, 300, 0)'),
    ('{x, y, z}', '({x: 1300, y: 300, z: 0})'),
    ('{x, y}', '({x: 1300, y: 300})'),
    ('{x, y, z: value.z || 0}', '({x: 1300, y: 300, z: value.z || 0})'),
    ('[x, y, z]', '[1300, 300, 0]'),
    ('number', '1300'),
    ('"1300 300 0"', '"1300 300 0"'),
    ('new Vec2(1300, 300)', 'new Vec2(1300, 300)'),
    ('{x, y, z} + extra key', '({x: 1300, y: 300, z: 0, w: 1})'),
    ('addText override', '({x: parseFloat(scriptProperties.baseX), y: parseFloat(scriptProperties.baseY), z: 0})',
     "export var scriptProperties = createScriptProperties().addText({name: 'baseX', label: 'x', value: '0'})"
     ".addText({name: 'baseY', label: 'y', value: '0'}).finish();\n", {'baseX': '1300', 'baseY': '300'}),
    ('addSlider override', '({x: scriptProperties.sx, y: scriptProperties.sy, z: 0})',
     "export var scriptProperties = createScriptProperties().addSlider({name: 'sx', label: 'x', value: 0, min: 0, max: 2000})"
     ".addSlider({name: 'sy', label: 'y', value: 0, min: 0, max: 2000}).finish();\n", {'sx': 1300, 'sy': 300}),
    ('addText, no override', '({x: parseFloat(scriptProperties.baseX) + 1300, y: parseFloat(scriptProperties.baseY) + 300, z: 0})',
     "export var scriptProperties = createScriptProperties().addText({name: 'baseX', label: 'x', value: '0'})"
     ".addText({name: 'baseY', label: 'y', value: '0'}).finish();\n", {}),
]


def make(root):
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    for i, case in enumerate(CASES):
        expr, preamble, props = (case[1], case[2], case[3]) if len(case) > 2 else (case[1], '', {})
        out = '%s/or_%02d' % (root, i)
        os.makedirs(out + '/fonts', exist_ok=True)
        shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
        json.dump({"file": "scene.json", "type": "scene", "title": "origin return", "general": {"properties": {}}},
                  open(out + '/project.json', 'w'))
        origin = "960 540 0"
        if expr is not None:
            origin = {"script": "'use strict';\n%sexport function update(value) {\n  return %s;\n}\n" % (preamble, expr),
                      "scriptproperties": props, "value": "960 540 0"}
        text = {"id": 10, "name": "t", "origin": origin, "visible": True, "text": "WWWW", "font": "fonts/mono.ttf",
                "pointsize": 120.0, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "center",
                "verticalalign": "center", "padding": 0, "size": "700 300"}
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
        label = case[0]
        path = last_frame('%s/or_%02d' % (root, i))
        if path is None:
            print('%-26s missing' % label)
            continue
        image = Image.open(path).convert('RGB')
        if we:
            image = image.crop((4, 30, image.width, image.height))
        mask = np.asarray(image).astype(np.float32).sum(axis=2) > 200
        if not mask.any():
            print('%-26s gone' % label)
            continue
        ys, xs = np.nonzero(mask)
        print('%-26s centre %6.0f %6.0f  of %d x %d' % (label, (xs.min() + xs.max()) / 2, (ys.min() + ys.max()) / 2,
                                                       mask.shape[1], mask.shape[0]))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        print(__doc__)

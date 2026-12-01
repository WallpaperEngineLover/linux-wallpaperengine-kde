#!/usr/bin/env python3
"""The editor's "Full Composition Layer" (`models/util/projectlayer.json`: passthrough, autosize, `projectlayer: true`, 3669322316 uses it for a foliage sway
effect): an effect on it applies to everything drawn below it and not to what is drawn above.

    project_layer.py make <outdir>
    project_layer.py read <we frame> <ours png>      mean colour of the picture, the red text (below the layer) and the blue text (above it)

Scene 1920x1080: the centurion picture, a red text (left), the composition layer with a green `tint` effect (color 0.2 1 0.2), a blue
text (right). WE and this engine have to tint the picture and the red text and leave the blue one alone. (Solid layers are no markers:
live WE draws none of a loose folder's `models/util/solidlayer.json` layers unless their material and the `flat` shader are copied into
the scene, like the effects.)
"""
import json
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = '/workspace/SteamLibrary/steamapps/workshop/content/431960/2515150033/scene.pkg'
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
SOLID = "models/util/solidlayer.json"
SQUARES = {"red": (600, 540), "blue": (1320, 540)}


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    for folder in ('materials', 'shaders'):
        shutil.copytree(ASSETS + '/effects/tint/' + folder, out + '/' + folder, dirs_exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "project layer", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    os.makedirs(out + '/fonts', exist_ok=True)
    shutil.copy(ASSETS + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    square = lambda id_, name, x, y, color: {"id": id_, "name": name, "origin": "%d %d 0" % (x, y), "visible": True, "text": "WWW",
                                              "font": "fonts/mono.ttf", "pointsize": 160.0, "color": color, "alpha": 1.0,
                                              "horizontalalign": "center", "verticalalign": "center", "padding": 0, "size": "500 300"}
    objects = [
        {"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True},
        square(14, "red", *SQUARES["red"], "1 0 0"),
        {"id": 15, "name": "Full Composition Layer", "image": "models/util/projectlayer.json", "origin": "960 540 0", "size": "1920 1080",
         "visible": True, "effects": [{"file": "effects/tint/effect.json", "id": 16, "name": "", "visible": True,
                                       "passes": [{"id": 17, "constantshadervalues": {"color": "0.2 1 0.2"}}]}]},
        square(18, "blue", *SQUARES["blue"], "0 0 1"),
    ]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def load(path, we):
    img = Image.open(path).convert('RGB')
    img = img.crop((4, 30, img.width, img.height)) if we else img.crop((0, 0, 1916, 1050))
    return np.asarray(img.resize((1920, 1080)), np.float32)


def read(we_path, ours_path):
    we, ours = load(we_path, True), load(ours_path, False)
    print('%-10s %-18s %-18s' % ('', 'WE', 'ours'))
    boxes = {"picture": (100, 100, 400, 300)}
    for name, (x, y) in SQUARES.items():
        boxes[name] = (x - 150, 1080 - y - 20, x + 150, 1080 - y + 20)
    for name, (x0, y0, x1, y1) in boxes.items():
        if name == "picture":
            x0, y0, x1, y1 = 100, 100, 400, 300
        pick = lambda img: (lambda t: t[np.argsort(t.sum(1))[-max(1, len(t) // 50):]].mean(0).round(0).astype(int))(img[y0:y1, x0:x1].reshape(-1, 3)) if name != "picture" \
            else img[y0:y1, x0:x1].reshape(-1, 3).mean(0).round(0).astype(int)
        a, b = pick(we), pick(ours)
        print('%-10s %-18s %-18s' % (name, a.tolist(), b.tolist()))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

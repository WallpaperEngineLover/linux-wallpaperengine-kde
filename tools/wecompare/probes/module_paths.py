#!/usr/bin/env python3
"""Which import paths of a SceneScript resolve in live Wallpaper Engine and in this engine (2.9.72 refuses control
characters, ':' and empty, "." or ".." parts with "Invalid SceneScript module path."; ".js" is added unless the name
ends in it). One text line per path: "NN ok" when the module loaded, the default "NN -" when the script failed.

    module_paths.py make <outdir>
"""
import json
import os
import shutil
import sys

PATHS = ['WEMath', 'wemath.js', 'WEMATH.JS', './WEMath', 'sub/../WEMath', 'WEMath/', '/WEMath', 'a:WEMath',
         'wemath.jsx', 'WEMath\\\\', 'nosuch']
SCRIPT = """
'use strict';
import * as m from '%s';
export function update(value) { return '%02d ok ' + typeof m; }
"""


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "module paths", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = [{"id": 1, "name": "img", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0.05 0.05 0.08", "alpha": 1.0, "visible": True}]
    for i, path in enumerate(PATHS):
        objects.append({"id": 10 + i, "name": "out%d" % i, "origin": "10 %d 0" % (1060 - i * 38), "visible": True,
                        "text": {"script": SCRIPT % (path, i), "value": "%02d -" % i}, "font": "fonts/mono.ttf",
                        "pointsize": 9, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left",
                        "verticalalign": "center", "padding": 0, "size": "1500 36"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
"""A script on an effect's own `visible` (3151551777's night and sunset LUT effects follow shared.shownight, set by another layer's script).

    effect_visible_script.py make <outdir>
    effect_visible_script.py read <png>     prints the mean brightness: near 0 when the effect's visible script ran, bright without

Scene 1920x1080: a hidden helper layer whose `alpha` script sets shared.show = true, and a full screen picture (2515150033's centurion) with an opacity 0.01 effect whose `visible` is {"script": returns shared.show === true, "value": false}. Live WE and ours must both draw near black (the tint effect leaves a solid layer alone, so opacity).
Before the fix ours never registered an effect's visible script, 3151551777 stayed at day brightness (diff 56 to WE, 6 after).
"""
import json
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

SOLID = "models/util/solidlayer.json"
HELPER = "'use strict';\nexport function update(value) {\n\tshared.show = true;\n\treturn value;\n}\n"
SHOW = "'use strict';\nexport function update(value) {\n\treturn shared.show === true;\n}\n"


PKG = '/workspace/SteamLibrary/steamapps/workshop/content/431960/2515150033/scene.pkg'


ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def make(out):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    # a package carries the dependencies of the effects it uses (materials/effects/opacity.json, shaders/effects/opacity.*)
    for folder in ('materials', 'shaders'):
        shutil.copytree(ASSETS + '/effects/opacity/' + folder, out + '/' + folder, dirs_exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "effect visible script", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    helper = {"id": 10, "name": "helper", "image": SOLID, "origin": "100 100 0", "size": "100 100", "visible": False,
              "alpha": {"script": HELPER, "value": 1.0}}
    main = {"id": 11, "name": "main", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True,
            "effects": [{"file": "effects/opacity/effect.json", "id": 12, "name": "", "visible": {"script": SHOW, "value": False},
                         "passes": [{"id": 13, "constantshadervalues": {"alpha": 0.01}}]}]}
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": [helper, main]}, open(out + '/scene.json', 'w'), indent=1)


def read(path):
    img = np.asarray(Image.open(path).convert('RGB'))
    h, w = img.shape[:2]
    print(round(float(img.mean()), 1))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 3 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        sys.exit(__doc__)

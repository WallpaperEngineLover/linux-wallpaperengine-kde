"""Units of a script on a rad2deg effect constant (the transform effect's `angle`, "conversion":"rad2deg"; 3598757490's clock hands return engine.timeOfDay * 720).

    angle_script_units.py make <rootdir>          writes <rootdir>/angle_A .. angle_F, one scene each
    angle_script_units.py read <A.png> <other.png> [--we]    mean difference of the other frame to A (0 = identical)

Each scene is 2515150033's centurion picture full screen with the transform effect (UV mode) and one `angle`:
A: 1.5707964 as a plain value (radians in scene.json), B: a script returning 90, C: a script returning 1.5707964, D: 0, E: a script returning its own `value` with the scene value 1.5707964 (degrees in: 90 = like A, radians in: 1.57 degrees = like D), F: control, `value * 0 + 90`.
If a script's number is degrees like in the clock hands, B equals A, otherwise C does.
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


def script(number):
    return "'use strict';\nexport function update(value) {\n\treturn %s;\n}\n" % number


def layer(angle):
    return {"id": 11, "name": "main", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True,
            "effects": [{"file": "effects/transform/effect.json", "id": 12, "name": "", "visible": True,
                         "passes": [{"id": 13, "constantshadervalues": {"angle": angle}}]}]}


def make(root):
    here = os.path.dirname(os.path.abspath(__file__))
    cases = {'A': 1.5707964, 'B': {"script": script(90), "value": 0.0}, 'C': {"script": script(1.5707964), "value": 0.0}, 'D': 0.0,
             'E': {"script": script('value'), "value": 1.5707964}, 'F': {"script": script('value * 0 + 90'), "value": 0.0}}
    for name, angle in cases.items():
        out = '%s/angle_%s' % (root, name)
        subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                       stdout=subprocess.DEVNULL)
        for folder in ('materials', 'shaders'):
            shutil.copytree(ASSETS + '/effects/transform/' + folder, out + '/' + folder, dirs_exist_ok=True)
        json.dump({"file": "scene.json", "type": "scene", "title": "angle script units " + name, "general": {"properties": {}}},
                  open(out + '/project.json', 'w'))
        json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                   "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                               "cameraparallax": False}, "objects": [layer(angle)]}, open(out + '/scene.json', 'w'), indent=1)


def load(path, we):
    img = Image.open(path).convert('RGB')
    if we:
        img = img.crop((4, 30, 1920, 1080))
    return np.asarray(img.resize((960, 540)), np.float32)


def read(a, b, we):
    print(round(float(np.abs(load(a, we) - load(b, we)).mean()), 1))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
"""A static scene for WE's reflection setting: the background of Knight (item 2515150033) and its reflective sheet layer
(genericimage2 with LIGHTING and REFLECTION) as a plain image, two fixed point lights, no animation and no scripts, so live WE
(general.user.reflection true / false in its config.json) and this engine (--reflections on|off) can be compared pixel by pixel.

    reflection_probe.py make <outdir> [--v4]     --v4: genericimage4 and LightingV1 lights (scene version 3 style)
"""
import json
import os
import subprocess
import sys

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'


def make(out, v4=False):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p_sheet.', 'centurion 1080p_sheet_normal', 'centurion 1080p_sheet_mask',
                    'centurion 1080p.json', 'centurion 1080p_bg', 'materials/masks/centurion'], check=True, stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "reflection probe", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    json.dump({"autosize": True, "material": "materials/centurion 1080p_sheet.json"}, open(out + '/models/centurion 1080p_sheet.json', 'w'))
    if v4:
        mat = json.load(open(out + '/materials/centurion 1080p_sheet.json'))
        mat['passes'][0]['shader'] = 'genericimage4'
        mat['passes'][0]['combos'] = {"LIGHTING": 1, "REFLECTION": 1}
        mat['passes'][0]['constantshadervalues'] = {"metallic": 0.58, "reflectivity": 1, "roughness": 0.36}
        json.dump(mat, open(out + '/materials/centurion 1080p_sheet.json', 'w'), indent=1)
    objects = [
        {"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True},
        {"id": 21, "name": "sheet", "image": "models/centurion 1080p_sheet.json", "origin": "1153.02795 352.14566 0", "scale": "1.01558 1.01558 1.01558",
         "size": "1931 1772", "visible": True, "solid": True, "copybackground": True},
        {"id": 29, "name": "l1", "light": "lpoint" if v4 else "point", "color": "0.72157 0.35294 0.14902", "intensity": 1.0, "radius": 2048.0,
         "origin": "2124.54346 536.26215 588", "visible": True},
        {"id": 33, "name": "l2", "light": "lpoint" if v4 else "point", "color": "1 0.85098 0.77255", "intensity": 1.23, "radius": 2048.0,
         "origin": "172.64957 872.01721 331", "visible": True},
    ]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False, "ambientcolor": "0.16078 0.16078 0.16078", "skylightcolor": "0.3 0.3 0.3"},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], '--v4' in sys.argv)
    else:
        sys.exit(__doc__)

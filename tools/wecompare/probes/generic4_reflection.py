#!/usr/bin/env python3
"""The reflective car body of workshop item 3734636606 (generic4, REFLECTION 1, util/white) in a small perspective scene with
Knight's background behind it, for the `#ifdef HLSL` v_ScreenPos mirror of generic4.vert in live WE and in this engine.

    generic4_reflection.py make <outdir> [--eye "x y z"] [--center "x y z"] [--fov 60] [--obj key=value ...] [--const key=value ...] [--light key=value ...] [--lightconfig key=value ...] [--lit-bg] [--shader name] [--general key=value ...]

`--obj` sets keys of the car object (alpha, brightness, color), `--const` material constants of its passes (brightness, ...); `--light` overrides keys of the scene's light (light=ldirectional, angles, castshadow, cascadedistance0..2), `--lightconfig` writes `general.lightconfig` counts, `--lit-bg` makes the background plane a lit genericimage4 layer so shadows fall on it; `--shader` replaces the car's material shader (generic2, generic3, fur4, chroma4, foliage4); put `--general` last.
"""
import json
import os
import subprocess
import sys

CAR = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/3734636606/scene.pkg'
KNIGHT = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'


def make(out, eye, center, fov, extra=None, obj=None, const=None, light=None, lightconfig=None, lit_bg=False, shader=None):
    here = os.path.dirname(os.path.abspath(__file__))
    unpack = here + '/../../unpack_pkg.py'
    subprocess.run([sys.executable, unpack, CAR, out, 'carNoWheels'], check=True, stdout=subprocess.DEVNULL)
    subprocess.run([sys.executable, unpack, KNIGHT, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True, stdout=subprocess.DEVNULL)
    import glob
    for path in glob.glob(out + '/materials/models/carNoWheels/*.json'):
        text = open(path, errors='replace').read()
        material = json.loads(text.replace(',\n\t\t}', '\n\t\t}'))
        for item in material['passes']:
            item['constantshadervalues'].update({"color": "0.7 0.7 0.7", "metallic": 0.9, "reflectivity": 1.0, "roughness": 0.15, **(const or {})})
            item['combos']['REFLECTION'] = 1
            if shader:
                item['shader'] = shader
        json.dump(material, open(path, 'w'), indent=1)
    json.dump({"file": "scene.json", "type": "scene", "title": "generic4 reflection", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    bg_model = "models/centurion 1080p.json"
    if lit_bg:
        json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "enabled", "depthwrite": "enabled",
                               "shader": "genericimage4", "combos": {"LIGHTING": 1}, "constantshadervalues": {},
                               "textures": ["centurion 1080p_bg"]}]}, open(out + '/materials/bg_lit.json', 'w'))
        json.dump({"autosize": True, "material": "materials/bg_lit.json"}, open(out + '/models/bg_lit.json', 'w'))
        bg_model = "models/bg_lit.json"
    objects = [
        {"id": 13, "name": "bg", "image": bg_model, "origin": "-4.25 0.6 -9", "size": "30 17", "visible": True},
        {"id": 710, "name": "car", "model": "models/carNoWheels/carNoWheels.mdl", "origin": "-4.2525 0.5825 -1.9304",
         "angles": "-3.14159 1.57079 -3.14159", "scale": "0.0034 0.0102 0.03064", "visible": True, **(obj or {})},
        dict({"id": 29, "name": "l1", "light": "lpoint", "color": "1 0.9 0.8", "intensity": 3.0, "radius": 30.0, "origin": "-2 3 0", "visible": True},
             **(light or {})),
    ]
    json.dump({"version": 3, "camera": {"center": center, "eye": eye, "up": "0 1 0"},
               "general": {"orthogonalprojection": None, "fov": fov, "nearz": 0.01, "farz": 10000.0, "clearcolor": "0.1 0.1 0.3", "bloom": False,
                           "cameraparallax": False, "ambientcolor": "0.3 0.3 0.3", "skylightcolor": "0.4 0.4 0.5",
               **({"lightconfig": lightconfig} if lightconfig else {}), **(extra or {})}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


def pairs(a, flag):
    if flag not in a:
        return None
    out = {}
    for x in a[a.index(flag) + 1:]:
        if x.startswith('--'):
            break
        k, v = x.split('=', 1)
        out[k] = v == 'true' if v in ('true', 'false') else (float(v) if v.replace('.', '', 1).replace('-', '', 1).isdigit() else v.replace('_', ' '))
    return out


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 3 and a[1] == 'make':
        make(a[2], a[a.index('--eye') + 1] if '--eye' in a else "-4.25 1.5 2.0", a[a.index('--center') + 1] if '--center' in a else "-4.25 0.6 -1.9",
             float(a[a.index('--fov') + 1]) if '--fov' in a else 60.0,
             {k: (v == 'true' if v in ('true', 'false') else (float(v) if v.replace('.', '', 1).replace('-', '', 1).isdigit() else v.replace('_', ' ')))
              for k, v in (x.split('=', 1) for x in a[a.index('--general') + 1:])} if '--general' in a else None,
             pairs(a, '--obj'), pairs(a, '--const'), pairs(a, '--light'), pairs(a, '--lightconfig'), '--lit-bg' in a, a[a.index('--shader') + 1] if '--shader' in a else None)
    else:
        sys.exit(__doc__)

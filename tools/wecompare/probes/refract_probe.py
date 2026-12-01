#!/usr/bin/env python3
"""A static refractive particle (genericparticle with REFRACT and a normal map) over Knight's background, for the
HLSL only `screenRefractionOffset.y` flip of genericparticle.frag: one big drop that lives forever and does not move, so live
WE and this engine draw the same picture.

    refract_probe.py make <outdir> [--rot <degrees>] [--amount <refract amount, default 0.4>] [--rope]

`--rope` joins three particles with a genericropeparticle rope instead of one sprite (same REFRACT material).
"""
import json
import os
import subprocess
import sys

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'


def make(out, rotation=0.0, amount=0.4, combos=None, consts=None, textures=None, rope=False):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "refract probe", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    combos = combos if combos is not None else {"REFRACT": 1}
    consts = consts if consts is not None else {"ui_editor_properties_overbright": 1, "ui_editor_properties_refract_amount": amount}
    json.dump({"passes": [{"blending": "translucent", "combos": combos,
                           "constantshadervalues": consts,
                           "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled", "shader": "genericropeparticle" if rope else "genericparticle",
                           "textures": textures or ["particle/drop", "particle/drop_normal"]}]}, open(out + '/materials/particle/refdrop.json', 'w'))
    init = [{"name": "lifetimerandom", "min": 100000, "max": 100000}, {"name": "sizerandom", "min": 500, "max": 500}]
    if rotation:
        init.append({"name": "rotationrandom", "min": "0 0 %f" % rotation, "max": "0 0 %f" % rotation})
    emitters = [{"name": "boxrandom", "id": 1, "rate": 0, "instantaneous": 1, "distancemax": "0 0 0", "distancemin": "0 0 0", "origin": "0 0 0"}]
    if rope:
        emitters = [dict(emitters[0], id=1, origin="-300 -100 0"), dict(emitters[0], id=2, origin="0 150 0"),
                    dict(emitters[0], id=3, origin="300 -50 0")]
        init = [i for i in init if i["name"] != "sizerandom"] + [{"name": "sizerandom", "min": 200, "max": 200}]
    json.dump({"emitter": emitters,
               "initializer": init, "operator": [], "renderer": [{"name": "rope", "subdivision": 3}] if rope else [{"name": "sprite"}],
               "material": "materials/particle/refdrop.json", "maxcount": 3 if rope else 1, "flags": 0, "starttime": 0},
              open(out + '/particles/refdrop.json', 'w'), indent=1)
    objects = [{"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True},
               {"id": 40, "name": "drop", "particle": "particles/refdrop.json", "origin": "960 540 0", "scale": "1 1 1", "angles": "0 0 0",
                "visible": True}]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        def pairs(flag):
            return {a.split('=')[0]: float(a.split('=')[1]) if '.' in a.split('=')[1] else int(a.split('=')[1])
                    for a, f in zip(sys.argv[3:], sys.argv[2:]) if f == flag}
        combos = pairs('--combo')
        consts = pairs('--const')
        tex = [a for a, f in zip(sys.argv[3:], sys.argv[2:]) if f == '--tex']
        make(sys.argv[2], float(sys.argv[sys.argv.index('--rot') + 1]) if '--rot' in sys.argv else 0.0,
             float(sys.argv[sys.argv.index('--amount') + 1]) if '--amount' in sys.argv else 0.4,
             combos or None, consts or None, tex or None, '--rope' in sys.argv)
    else:
        sys.exit(__doc__)

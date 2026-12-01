#!/usr/bin/env python3
"""LightingV1 lights of every type on Knight's lit sheet (genericimage4, normal map, LIGHTING only) in live WE and in this
engine, one light type per scene. LIGHT_SHADER=genericimage2 swaps the sheet's shader (NORMALMAP 1).

    light_types.py make <outdir> <lpoint|lspot|ltube|ldirectional> [--reflection] [--shadow] [--cookie <name>|none] [--cascades d0,d1,d2] [--lightconfig] [--caster-only] [--lit-bg] [--set key=value ...]

`--cookie` makes a spot light project a texture (`usecookie`, `cookie` = e.g. cookie/flashlight2, `none` = usecookie without a name),
`--cascades` sets a directional light's shadow cascade distances, `--caster-only` draws the caster model but nothing casts a shadow (the baseline a `--shadow` frame is compared with), `--lit-bg` draws the bright background picture with a lit genericimage4 material so a shadow falls on something visible, `--lightconfig` writes the `general.lightconfig` counts the editor
would (one light of the type, `spotcookie` / `spotshadow` / `directionalshadow` / `pointshadow` when the light has them).
"""
import json
import os
import subprocess
import sys

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
LIGHTS = {
    'lpoint': {"light": "lpoint", "origin": "900 500 300", "radius": 1500.0, "intensity": 3.0, "color": "1 0.8 0.6"},
    'lspot': {"light": "lspot", "origin": "900 600 500", "angles": "0 0 0", "radius": 1800.0, "intensity": 4.0, "color": "0.8 0.9 1",
              "innercone": 15.0, "outercone": 40.0, "exponent": 2.0},
    'ltube': {"light": "ltube", "origin": "900 500 250", "radius": 1500.0, "intensity": 3.0, "color": "1 0.8 0.6", "controlpoint": "400 0 0"},
    'ldirectional': {"light": "ldirectional", "origin": "900 500 400", "angles": "30 20 0", "radius": 2000.0, "intensity": 2.0,
                     "color": "1 0.9 0.8"},
}


def make(out, kind, reflection=False, shadow=False, cookie=None, cascades=None, lightconfig=False, overrides=None, caster_only=False, lit_bg=False):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p_sheet.', 'centurion 1080p_sheet_normal',
                    'centurion 1080p_sheet_mask', 'centurion 1080p.json', 'centurion 1080p_bg', 'materials/masks/centurion'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "light " + kind, "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"autosize": True, "material": "materials/centurion 1080p_sheet.json"}, open(out + '/models/centurion 1080p_sheet.json', 'w'))
    material = json.load(open(out + '/materials/centurion 1080p_sheet.json'))
    pass0 = material['passes'][0]
    pass0['shader'] = os.environ.get('LIGHT_SHADER', 'genericimage4')
    pass0['combos'] = {"LIGHTING": 1, "REFLECTION": 1 if reflection else 0}
    if pass0['shader'] == 'genericimage2':
        pass0['combos']['NORMALMAP'] = 1
    pass0['constantshadervalues'] = {"metallic": 0.58, "reflectivity": 1, "roughness": 0.36}
    json.dump(material, open(out + '/materials/centurion 1080p_sheet.json', 'w'), indent=1)
    light = dict(LIGHTS[kind], id=29, name="l1", visible=True)
    light.update(overrides or {})
    if cookie is not None:
        light["usecookie"] = True
        if cookie != 'none':
            light["cookie"] = cookie
    if cascades:
        for index, distance in enumerate(cascades):
            light["cascadedistance%d" % index] = distance
    if shadow:
        light["castshadow"] = not caster_only
        subprocess.run([sys.executable, here + '/../../unpack_pkg.py', os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2828779339/scene.pkg', out, 'N square'], check=True, stdout=subprocess.DEVNULL)
    bg_model = "models/centurion 1080p.json"
    if lit_bg:
        json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                               "shader": "genericimage4", "combos": {"LIGHTING": 1}, "constantshadervalues": {},
                               "textures": ["centurion 1080p_bg"]}]}, open(out + '/materials/bg_lit.json', 'w'))
        json.dump({"autosize": True, "material": "materials/bg_lit.json"}, open(out + '/models/bg_lit.json', 'w'))
        bg_model = "models/bg_lit.json"
    objects = [
        {"id": 13, "name": "bg", "image": bg_model, "origin": "960 540 0", "size": "1920 1080", "visible": True},
        {"id": 21, "name": "sheet", "image": "models/centurion 1080p_sheet.json", "origin": "1153.02795 352.14566 0", "scale": "1.01558 1.01558 1.01558",
         "size": "1931 1772", "visible": True, "solid": True, "copybackground": True},
        light,
    ]
    if shadow:
        objects.append({"id": 80, "name": "caster", "model": "models/N square/N square.mdl", "origin": "1000 450 150", "scale": "200 200 200",
                        "angles": "20 30 0", "visible": True, "castshadow": not caster_only, "locktransforms": False, "parallaxDepth": "0 0"})
    general = {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
               "cameraparallax": False, "ambientcolor": "0.16 0.16 0.16", "skylightcolor": "0.3 0.3 0.3"}
    if lightconfig:
        config = {kind[1:]: 1}
        if kind == 'lspot' and cookie is not None:
            config['spotshadowcookie' if shadow else 'spotcookie'] = 1
        elif shadow and not caster_only and kind in ('lspot', 'lpoint', 'ldirectional'):
            config[{'lspot': 'spotshadow', 'lpoint': 'pointshadow', 'ldirectional': 'directionalshadow'}[kind]] = 1
        general['lightconfig'] = config
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": general,
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'make':
        a = sys.argv
        make(a[2], a[3], '--reflection' in a, '--shadow' in a or '--caster-only' in a, a[a.index('--cookie') + 1] if '--cookie' in a else None,
             [float(x) for x in a[a.index('--cascades') + 1].split(',')] if '--cascades' in a else None, '--lightconfig' in a,
             {k: (float(v) if v.replace('.', '', 1).replace('-', '', 1).isdigit() else v.replace('_', ' '))
              for k, v in (x.split('=', 1) for x in a[a.index('--set') + 1:] if '=' in x)} if '--set' in a else None, '--caster-only' in a, '--lit-bg' in a)
    else:
        sys.exit(__doc__)

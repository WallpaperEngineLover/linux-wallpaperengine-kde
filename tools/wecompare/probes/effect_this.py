#!/usr/bin/env python3
"""Members of `thisObject` in the script of an effect's own `visible`, written as text lines.

    effect_this.py make <outdir>

The scene has an image layer `b3` with an opacity effect named `fxprobe` whose `visible` has a script; the script writes
what `thisObject` is into the text layers o0..o5 (same lines as material_this.py, where `same=` compares with the layer
`b3`). Render with render_we.py and render_ours.sh, read the lines with line_pairs.py / line_diff.py.
"""
import json, os, shutil, sys

THIS = """'use strict';
export function update(value) {
  const set = (i, t) => { thisScene.getLayer('o' + i).text = String(t); };
  if (typeof thisObject !== 'object' || thisObject === null) { set(0, 'type ' + typeof thisObject); return value; }
  const own = Object.getOwnPropertyNames(thisObject);
  const names = new Set(own);
  for (let o = Object.getPrototypeOf(thisObject); o && o !== Object.prototype; o = Object.getPrototypeOf(o)) Object.getOwnPropertyNames(o).forEach(n => names.add(n));
  set(0, 'own ' + own.sort().join(','));
  set(1, 'all ' + [...names].sort().join(','));
  set(2, [...names].sort().map(n => { let t; try { t = typeof thisObject[n]; } catch (e) { t = 'T'; } return n + ':' + t; }).join(' '));
  set(3, Object.prototype.toString.call(thisObject) + ' same=' + (thisObject === thisScene.getLayer('b3')) + ' name=' + thisObject.name);
  set(4, [...names].sort().filter(n => typeof thisObject[n] !== 'function').map(n => { let v; try { v = thisObject[n]; } catch (e) { v = 'T'; } return n + '=' + (v && typeof v === 'object' ? JSON.stringify(v) : String(v)); }).join(' '));
  set(5, 'proto ' + (Object.getPrototypeOf(thisObject) === Object.prototype) + ' ctor ' + (thisObject.constructor ? thisObject.constructor.name : 'none'));
  return value;
}
"""



ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    shutil.copy(ASSETS + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    for folder in ('materials', 'shaders'):
        shutil.copytree(ASSETS + '/effects/opacity/' + folder, out + '/' + folder, dirs_exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "effect this", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    solid = "models/util/solidlayer.json"
    objects = [{"id": 1, "name": "bg", "image": solid, "size": "1920 1080", "origin": "960 540 0", "color": "0 0 0",
                "alpha": 1.0, "visible": True},
               {"id": 13, "name": "b3", "image": solid, "size": "300 300", "origin": "1500 200 0", "color": "1 1 1",
                "alpha": 1.0, "visible": True,
                "effects": [{"file": "effects/opacity/effect.json", "id": 14, "name": "fxprobe",
                             "visible": {"script": THIS, "value": True, "scriptproperties": {}},
                             "passes": [{"id": 15, "constantshadervalues": {"alpha": 0.5}}]}]}]
    for i in range(6):
        objects.append({"id": 30 + i, "name": "o%d" % i, "origin": "10 %d 0" % (1000 - i * 90), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": "-", "font": "fonts/mono.ttf", "pointsize": 6.0,
                        "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left", "verticalalign": "top", "padding": 0,
                        "size": "1880 80", "maxwidth": 1880})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        sys.exit(__doc__)

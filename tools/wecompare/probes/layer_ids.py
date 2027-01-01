#!/usr/bin/env python3
"""Which id does a layer made by a script (createLayer, duplicateLayer) get, in live Wallpaper Engine and in this engine?

    layer_ids.py make <outdir> <variant>     (variants: layer_ids.py list)
    layer_ids.py list

wallpaper64 2.9.23 `sub_14019D9F0`: an object's json "id" (int / uint / real, non-zero) is taken and kept in the scene's
id set (scene + 8336); otherwise `sub_14019D8D0` hands out ++counter (from 0), skipping ids in the set. Scripts cannot
read a layer's id, but getLayerByID finds a layer by it: the probe looks every new layer up under 1..400 and under
2000000000.. (this engine's old base) and prints the ids that answer, one line per layer.
"""
import json, os, shutil, sys

HOST = """
'use strict';
let frames = 0;
function idOf(layer) {
  const ids = [];
  for (let n = 0; n <= 400; ++n) if (thisScene.getLayerByID(String(n)) === layer) ids.push(n);
  for (let n = 2000000000; n < 2000000010; ++n) if (thisScene.getLayerByID(String(n)) === layer) ids.push(n);
  return ids.length ? ids.join(',') : 'none';
}
export function update(value) {
  if (++frames === 3) {
    const lines = [];
    const made = [];
    try {
%s
    } catch (e) { lines.push('THROW ' + e.name + ': ' + String(e.message).slice(0, 40)); }
    for (const [n, l] of made) lines.push(n + ' ' + (l ? idOf(l) : 'null'));
    for (const n of %s) { const l = thisScene.getLayer(n); lines.push('old ' + n + ' ' + (l ? idOf(l) : 'null')); }
    shared.lines = lines;
  }
  return value;
}
"""
TEXT = """
'use strict';
export function update(value) { return (shared.lines && shared.lines[%d]) || '-'; }
"""

SOLID = "models/util/solidlayer.json"


def created(n, extra=''):
    return "made.push(['%s', thisScene.createLayer({image: '%s', name: '%s', origin: '%d 900 0', size: '40 40'%s})]);" % (
        n, SOLID, n, 200 + 60 * (ord(n[-1]) % 20), extra)


MESH = {"name": "mesh", "model": "models/N square/N square.mdl", "origin": "1200 300 0", "scale": "100 100 100",
        "angles": "0 0 0", "visible": True, "locktransforms": False, "parallaxDepth": "0 0", "perspective": False}


def prepare(out, kind):
    here = os.path.dirname(os.path.abspath(__file__))
    if kind == 'mesh':
        import subprocess
        sys.path.insert(0, here)
        from api_cases import MESH_PKG
        subprocess.run([sys.executable, here + '/../../unpack_pkg.py', MESH_PKG, out, 'N square'], check=True,
                       stdout=subprocess.DEVNULL)
    elif kind == 'children':
        os.makedirs(out + '/particles', exist_ok=True)
        os.makedirs(out + '/materials/particle', exist_ok=True)
        json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                               "depthwrite": "disabled", "shader": "genericparticle", "textures": ["particle/halo"]}]},
                  open(out + '/materials/particle/halo.json', 'w'))
        child = {"name": "particles/example.json", "type": "static", "origin": "0 0 0", "scale": "1 1 1",
                 "angles": "0 0 0", "maxcount": 10}
        for name, count in (('parent', 1), ('parent2', 2)):
            json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": 5, "distancemax": "100 100 0",
                                    "distancemin": "0 0 0"}],
                       "initializer": [{"name": "lifetimerandom", "min": 4, "max": 4}],
                       "operator": [{"name": "movement"}], "material": "materials/particle/halo.json",
                       "maxcount": 20, "flags": 0, "starttime": 0,
                       "children": [dict(child, id=k + 1) for k in range(count)]},
                      open(out + '/particles/%s.json' % name, 'w'))


VARIANTS = {
    'explicit': dict(ids=True, body=[created('n1'), created('n2'), created('n3')], old=['a', 'b']),
    'high': dict(ids=True, base=100, body=[created('n1'), created('n2')], old=['a', 'b']),
    'noid': dict(ids=False, body=[created('n1'), created('n2')], old=['a', 'b', 'c']),
    'jsonid': dict(ids=True, body=[created('n1', ", id: 250"), created('n2', ", id: 2"), created('n3'),
                                   created('n4', ", id: '260'"), created('n5', ", id: 0")], old=['a', 'b']),
    'destroy': dict(ids=True, body=[created('n1'), "thisScene.destroyLayer(made[0][1]);", created('n2'), created('n3')],
                    old=['a']),
    'effects': dict(ids=True, effects=True, body=[created('n1'), created('n2')], old=['a']),
    'bloom': dict(ids=True, base=100, general={"bloom": True}, body=[created('n1')], old=['a']),
    'hdr': dict(ids=True, base=100, general={"bloom": True, "hdr": True}, body=[created('n1')], old=['a']),
    'compose': dict(ids=True, base=100, extra=[{"name": "cl", "image": "models/util/composelayer.json",
                                                "size": "100 100", "origin": "100 100 0", "visible": True}],
                    body=[created('n1')], old=['a']),
    'fullscreen': dict(ids=True, base=100, extra=[{"name": "fs", "image": "models/util/fullscreenlayer.json",
                                                   "size": "1920 1080", "origin": "960 540 0", "visible": True}],
                       body=[created('n1')], old=['a']),
    'particles': dict(ids=True, base=100, extra=[{"name": "pt", "particle": "particles/example.json",
                                                  "origin": "960 300 0", "visible": True}],
                      body=[created('n1')], old=['a']),
    'particles2': dict(ids=True, base=100, extra=[{"name": "pt", "particle": "particles/example.json",
                                                   "origin": "960 300 0", "visible": True},
                                                  {"name": "pt2", "particle": "particles/example.json",
                                                   "origin": "760 300 0", "visible": True}],
                       body=[created('n1')], old=['a']),
    'sound': dict(ids=True, base=100, extra=[{"name": "snd", "sound": [], "volume": 0, "visible": True,
                                              "origin": "0 0 0"}],
                  body=[created('n1')], old=['a']),
    'twotext': dict(ids=True, base=100, extra=[{"name": "mark2", "origin": "1500 240 0", "visible": True, "text": "X",
                                                "font": "systemfont_arial", "pointsize": 40.0, "color": "1 1 1",
                                                "alpha": 1.0, "horizontalalign": "left", "verticalalign": "center",
                                                "padding": 0, "size": "200 100"}],
                    body=[created('n1')], old=['a']),
    'created2': dict(ids=True, base=100, body=[created('n1'), "made.push(['p1', thisScene.createLayer({particle: "
                                                "'particles/example.json', name: 'p1', origin: '600 600 0'})]);",
                                                created('n2')], old=['a']),
    'createnew': dict(ids=True, base=100, body=["made.push(['n1', thisScene.createLayer({image: "
                                                 "'models/util/composelayer.json', name: 'n1', origin: '300 300 0', "
                                                 "size: '40 40'})]);", created('n2')], old=['a']),
    'orderimg': dict(ids=True, base=100, fixed={"img": 2}, body=[created('n1')], old=['a']),
    'orderpt': dict(ids=True, base=100, first=True, fixed={"pt": 2},
                    extra=[{"name": "pt", "particle": "particles/example.json", "origin": "960 300 0", "visible": True}],
                    body=[created('n1')], old=['a']),
    'model': dict(ids=True, base=100, prepare='mesh', extra=[MESH], body=[created('n1')], old=['a']),
    'model2': dict(ids=True, base=100, prepare='mesh', extra=[MESH, dict(MESH, name='mesh2', origin='1400 300 0')],
                   body=[created('n1')], old=['a']),
    'children': dict(ids=True, base=100, prepare='children', extra=[{"name": "pc", "particle": "particles/parent.json",
                                                                     "origin": "960 300 0", "visible": True}],
                     body=[created('n1')], old=['a']),
    'children2': dict(ids=True, base=100, prepare='children', extra=[{"name": "pc", "particle": "particles/parent2.json",
                                                                      "origin": "960 300 0", "visible": True}],
                      body=[created('n1')], old=['a']),
    'dup': dict(ids=True, body=["made.push(['d1', thisScene.duplicateLayer(thisScene.getLayer('a'))]);",
                                "made.push(['d2', thisScene.duplicateLayer(thisScene.getLayer('a'))]);", created('n1')],
                old=['a']),
}


def make(out, variant):
    v = VARIANTS[variant]
    base = v.get('base', 1)
    if v.get('prepare'):
        prepare(out, v['prepare'])
    os.makedirs(out + '/fonts', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "layer ids " + variant, "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = [{"name": "img", "image": SOLID, "size": "1920 1080", "origin": "960 540 0",
                "color": "0.05 0.05 0.08", "alpha": 1.0, "visible": True}]
    for i, n in enumerate('abc'):
        objects.append({"name": n, "image": SOLID, "size": "10 10", "origin": "%d 10 0" % (1800 + i * 20),
                        "color": "0.4 0.4 0.4", "alpha": 1.0, "visible": True})
    if v.get('effects'):
        objects[1]["effects"] = [{"file": "effects/tint/effect.json", "id": base + 6, "name": "tintfx", "visible": True,
                                  "passes": [{"constantshadervalues": {"alpha": 0.5, "color": "0 1 0"}}]}]
    objects.append({"name": "mark", "origin": "1500 540 0", "visible": True, "text": "WE", "font": "fonts/mono.ttf",
                    "pointsize": 140.0, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left",
                    "verticalalign": "center", "padding": 0, "size": "500 300"})
    extra = [dict(o) for o in v.get('extra', [])]
    objects = extra + objects if v.get('first') else objects + extra
    body = '\n'.join('      ' + line for line in v['body'])
    objects.append({"name": "probe", "origin": "0 0 0",
                    "visible": {"script": HOST % (body, json.dumps(v['old'])), "value": True}})
    if v['ids']:
        for i, o in enumerate(objects):
            o["id"] = v.get('fixed', {}).get(o["name"], base + i)
    for i in range(16):
        o = {"name": "out%d" % i, "origin": "10 %d 0" % (1060 - i * 38), "scale": "1 1 1",
             "angles": "0 0 0", "visible": True, "text": {"script": TEXT % i, "value": "-"},
             "font": "fonts/mono.ttf", "pointsize": 9, "color": "1 1 1", "alpha": 1.0,
             "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "1500 36"}
        o["id"] = 300 + i
        objects.append(o)
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False, **v.get('general', {})},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if sys.argv[1:2] == ['list']:
        print('\n'.join(VARIANTS))
    elif len(sys.argv) >= 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

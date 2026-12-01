#!/usr/bin/env python3
"""Members of `thisObject` in the script of an image object's own material constant, written as text lines.

    material_this.py make <outdir>

The scene has an image layer `b3` whose model's material has the constant `v` with a script; the script writes what
`thisObject` is into the text layers o0..o5. Render with render_we.py and render_ours.sh, read the lines with
line_pairs.py.
"""
import json, os, sys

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


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    import shutil
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    for d in ('materials', 'models', 'shaders/probe'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "script types", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    open(out + '/shaders/probe/mat.vert', 'w').write("""
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
}
""")
    open(out + '/shaders/probe/mat.frag', 'w').write("""
uniform sampler2D g_Texture0; // {"hidden":true}
uniform vec4 g_V; // {"material":"v","label":"v","default":"0.5 0.5 0.5 1"}
varying vec2 v_TexCoord;
void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
	gl_FragColor = vec4(g_V.rgb, albedo.a);
}
""")
    json.dump({"material": "materials/probe_mat.json", "autosize": False}, open(out + '/models/probe_mat.json', 'w'))
    json.dump({"passes": [{"shader": "probe/mat", "blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                           "depthwrite": "disabled", "textures": ["util/white"],
                           "constantshadervalues": {"v": {"value": "0.5 0.5 0.5 1", "script": THIS,
                                                          "scriptproperties": {}}}}]},
              open(out + '/materials/probe_mat.json', 'w'), indent=1)
    solid = "models/util/solidlayer.json"
    objects = [{"id": 1, "name": "bg", "image": solid, "size": "1920 1080", "origin": "960 540 0", "color": "0 0 0",
                "alpha": 1.0, "visible": True},
               {"id": 13, "name": "b3", "image": "models/probe_mat.json", "size": "300 300", "origin": "1500 200 0",
                "color": "1 1 1", "alpha": 1.0, "visible": True}]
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

#!/usr/bin/env python3
"""Does assigning `layer.size` change what is drawn, in live Wallpaper Engine and in this engine?

    size_assign.py make <outdir> [--image]
    size_assign.py read <png> [--we]

Three white solid layers of 100x100 (image `a`, `b`, `c`), a script sets a.size = Vec2(300, 200), (b untouched) and
c.scale = Vec3(2, 2, 1) in its third update (with --image the layers are image objects painting white through a probe shader, which live WE draws, solid layers it does not); `read` prints the white bounding box of each (left, middle, right third).
"""
import json, os, shutil, sys
import numpy as np
from PIL import Image

HOST = """
'use strict';
let frames = 0;
export function update(value) {
  if (++frames === 3) {
    try { thisScene.getLayer('a').size = new Vec2(300, 200); } catch (e) { }
    thisScene.getLayer('c').scale = new Vec3(2, 2, 1);
  }
  return value;
}
"""


def paint_material(out):
    for d in ('materials', 'models', 'shaders/probe'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    open(out + '/shaders/probe/white.vert', 'w').write("""
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
}
""")
    open(out + '/shaders/probe/white.frag', 'w').write("""
uniform sampler2D g_Texture0; // {"hidden":true}
varying vec2 v_TexCoord;
void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
	gl_FragColor = vec4(1.0, 1.0, 1.0, albedo.a);
}
""")
    json.dump({"material": "materials/probe_white.json", "autosize": False}, open(out + '/models/probe_white.json', 'w'))
    json.dump({"passes": [{"shader": "probe/white", "blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                           "depthwrite": "disabled", "textures": ["util/white"]}]},
              open(out + '/materials/probe_white.json', 'w'), indent=1)


def make(out, image=False):
    os.makedirs(out + '/fonts', exist_ok=True)
    shutil.copy(os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets') + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    # a solid layer's material is not in WE's assets, real scenes ship it in their package; the keyorder probe has a copy
    src = os.path.expanduser('~/.local/share/we_live/tests/keyorder/probe/materials')
    if os.path.isdir(src):
        shutil.copytree(src, out + '/materials', dirs_exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "size assign", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    solid = "models/util/solidlayer.json"
    if image:
        paint_material(out)
    objects = [{"id": 1, "name": "bg", "image": solid, "size": "1920 1080", "origin": "960 540 0", "color": "0.05 0.05 0.08",
                "alpha": 1.0, "visible": True}]
    for i, (n, x) in enumerate((('a', 400), ('b', 960), ('c', 1500))):
        objects.append({"id": 2 + i, "name": n, "image": "models/probe_white.json" if image else solid, "size": "100 100", "origin": "%d 540 0" % x,
                        "color": "1 1 1", "alpha": 1.0, "visible": True})
    # WE draws nothing for a scene of solid layers only, a text layer makes it show
    objects.append({"id": 90, "name": "mark", "origin": "960 1000 0", "visible": True, "text": "WE", "font": "fonts/mono.ttf",
                    "pointsize": 20.0, "color": "0.5 0.5 0.5", "alpha": 1.0, "horizontalalign": "left",
                    "verticalalign": "center", "padding": 0, "size": "200 60"})
    objects.append({"id": 9, "name": "probe", "origin": "0 0 0", "visible": {"script": HOST, "value": True}})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False, "ambientcolor": "0.2 0.2 0.2", "skylightcolor": "0.3 0.3 0.3"},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(path, we):
    im = Image.open(path).convert('RGB')
    if we:
        im = im.crop((4, 30, im.width, im.height))
    a = np.asarray(im).astype(int)
    h, w = a.shape[:2]
    white = a.min(axis=2) > 200
    for n, (lo, hi) in (('a', (0, 0.33)), ('b', (0.33, 0.66)), ('c', (0.66, 1.0))):
        m = np.zeros_like(white)
        m[:, int(lo * w):int(hi * w)] = white[:, int(lo * w):int(hi * w)]
        ys, xs = np.nonzero(m)
        print(n, 'none' if not len(xs) else 'width %.0f height %.0f (of 1920x1080)' % ((xs.max() - xs.min() + 1) * 1920 / w, (ys.max() - ys.min() + 1) * 1080 / h))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], '--image' in sys.argv)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

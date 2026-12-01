#!/usr/bin/env python3
"""Does createLayer find an asset of the wallpaper's workshop dependency under its original name, in live Wallpaper
Engine and in this engine (scenescript64 sub_18162EFA0 / sub_181653460: when the path is not in the file system, the
resolver tries workshop/<dependency>/...)?

    create_layer_dependency.py make <outdir> [--pkg]      (--pkg packs everything but project.json into scene.pkg)
    create_layer_dependency.py read <png> [--we]

The project declares dependency 777 and ships the model only as models/workshop/777/dep_bar.json. In the third update a script
creates three layers painting white squares with the object form: `A` {image: 'models/dep_bar.json'} (only the
workshop copy exists), `B` {image: 'models/plain.json'} (exists, the control that the squares draw at all) and `C`
{image: 'models/nowhere.json'}. The copy sits under models/workshop/777 and under models/workshop/<name of the scene folder> (the dependency alias layout `<dir>/workshop/<id>/<file>`; `COPY=777` or `COPY=self` makes only one).
`read` prints which of the three squares (left, middle, right third) is drawn.
"""
import json, os, shutil, sys
import numpy as np
from PIL import Image

HOST = """
'use strict';
let frames = 0;
export function update(value) {
  if (++frames === 3) {
    thisScene.createLayer({image: 'models/dep_bar.json', name: 'A', origin: '400 540 0', size: '200 200'});
    thisScene.createLayer({image: 'models/plain.json', name: 'B', origin: '960 540 0', size: '200 200'});
    thisScene.createLayer({image: 'models/nowhere.json', name: 'C', origin: '1500 540 0', size: '200 200'});
  }
  return value;
}
"""


def make(out):
    for d in ('materials', 'shaders/probe', 'fonts'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    shutil.copy(os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
                + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "create layer dependency", "dependency": "777",
               "general": {"properties": {}}}, open(out + '/project.json', 'w'))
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
    json.dump({"passes": [{"shader": "probe/white", "blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                           "depthwrite": "disabled", "textures": ["util/white"]}]},
              open(out + '/materials/probe_white.json', 'w'), indent=1)
    folder = os.path.basename(out.rstrip('/'))
    copies = {'777': ['models/workshop/777'], 'self': ['models/workshop/' + folder]}.get(
        os.environ.get('COPY'), ['models/workshop/777', 'models/workshop/' + folder])
    for where in copies:
        os.makedirs(os.path.join(out, where), exist_ok=True)
        json.dump({"material": "materials/probe_white.json", "autosize": False}, open(os.path.join(out, where, 'dep_bar.json'), 'w'))
    os.makedirs(out + '/models', exist_ok=True)
    json.dump({"material": "materials/probe_white.json", "autosize": False}, open(out + '/models/plain.json', 'w'))
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080", "origin": "960 540 0",
                "color": "0 0 0", "alpha": 1.0, "visible": True},
               {"id": 90, "name": "mark", "origin": "960 1000 0", "visible": True, "text": "WE", "font": "fonts/mono.ttf",
                "pointsize": 20.0, "color": "0.5 0.5 0.5", "alpha": 1.0, "horizontalalign": "left",
                "verticalalign": "center", "padding": 0, "size": "200 60"},
               {"id": 9, "name": "probe", "origin": "0 0 0", "visible": {"script": HOST, "value": True}}]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def pack(out):
    import struct
    entries = []
    for root, _, files in os.walk(out):
        for f in files:
            full = os.path.join(root, f)
            rel = os.path.relpath(full, out).replace(os.sep, '/')
            if rel != 'project.json':
                entries.append((rel, open(full, 'rb').read()))
    for rel, _ in entries:
        os.remove(os.path.join(out, rel))
    header = b'PKGV0001'
    with open(out + '/scene.pkg', 'wb') as pkg:
        pkg.write(struct.pack('<I', len(header)) + header + struct.pack('<I', len(entries)))
        offset = 0
        for rel, data in entries:
            name = rel.encode()
            pkg.write(struct.pack('<I', len(name)) + name + struct.pack('<II', offset, len(data)))
            offset += len(data)
        for _, data in entries:
            pkg.write(data)


def read(path, we):
    im = Image.open(path).convert('RGB')
    if we:
        im = im.crop((4, 30, im.width, im.height))
    a = np.asarray(im).astype(int)
    h, w = a.shape[:2]
    white = a.min(axis=2) > 200
    white[:int(h * 0.12)] = False
    for n, (lo, hi) in (('A workshop copy only', (0, 0.4)), ('B plain path', (0.4, 0.7)), ('C nowhere', (0.7, 1.0))):
        count = int(white[:, int(lo * w):int(hi * w)].sum())
        print(n, 'drawn' if count > 50 else 'not drawn', count)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
        if '--pkg' in sys.argv:
            pack(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

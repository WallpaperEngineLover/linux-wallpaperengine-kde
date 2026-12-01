#!/usr/bin/env python3
"""What thisScene.createLayer (<string>) does with different spellings of an asset path, in live Wallpaper Engine and in this
engine (scenescript64 sub_181633290: backslashes, a leading slash, the extension's case, which folder the path starts in).

    create_layer_paths.py make <outdir> [case index]

A script calls createLayer once per case in its first update, notes the result and the layer count change and destroys
what it made. CLP_MODE=update1|init|late|obj picks when the script runs and whether createLayer gets the string or `{image: string}`
(default late), CLP_DESTROY=0 keeps what it made. Text layers show one line per case: `<n> <returned an object><layer count went up><has origin>`; read the
frame by eye (the case list is printed by `make`).
"""
import json, os, sys

CASES = [
    'models/util/solidlayer.json',
    'models\\util\\solidlayer.json',
    '/models/util/solidlayer.json',
    'MODELS/UTIL/SOLIDLAYER.JSON',
    'models/util/solidlayer.JSON',
    'materials/util/backbufferpassthrough.json',
    'particles/example.json',
    'foo/bar.json',
    'models/util/solidlayer',
    'models/util/nonexistent.json',
    'materials/util/black.tex',
    'sounds/nonexistent.mp3',
    'textures/white.tex',
    'particles/EXAMPLE.JSON',
    'Models/util/solidlayer.json',
]

HOST = """
'use strict';
let frames = 0;
function run() {
  if (shared.lines) return;
  const lines = [];
  const paths = %s;
  for (let i = 0; i < paths.length; ++i) {
    const before = thisScene.getLayerCount();
    let layer;
    let note = '';
    try { layer = thisScene.createLayer(%s); } catch (e) { layer = undefined; note = ' threw'; }
    const after = thisScene.getLayerCount();
    lines.push((i < 10 ? '0' : '') + i + ' ' + (layer ? 1 : 0) + (after > before ? 1 : 0) + (layer && layer.origin !== undefined ? 1 : 0) + note);
    %s
  }
  shared.lines = lines;
}
%s
"""
TEXT = """
'use strict';
export function update(value) { return (shared.lines && shared.lines[%d]) || '-'; }
"""


MODES = {
    'update1': ('paths[i]', "export function update(value) { run(); return value; }"),
    'init': ('paths[i]', "export function init(value) { run(); return value; }\nexport function update(value) { return value; }"),
    'late': ('paths[i]', "export function update(value) { if (++frames === 3) run(); return value; }"),
    'obj': ('{ image: paths[i] }', "export function update(value) { if (++frames === 3) run(); return value; }"),
}
MODE = os.environ.get('CLP_MODE', 'late')
DESTROY = '' if os.environ.get('CLP_DESTROY') == '0' else 'if (layer) { try { thisScene.destroyLayer(layer); } catch (e) {} }'


def make(out, only=None):
    import shutil
    cases = CASES if only is None else [CASES[only]]
    os.makedirs(out + '/fonts', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "createLayer paths", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = [{"id": 1, "name": "img", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0.05 0.05 0.08", "alpha": 1.0, "visible": True},
               {"id": 9, "name": "probe", "origin": "0 0 0",
                "visible": {"script": HOST % (json.dumps(cases), MODES[MODE][0], DESTROY, MODES[MODE][1]), "value": True}}]
    # render_we.py waits for a frame that is not flat, a few small lines of text on black are
    objects.append({"id": 60, "name": "mark", "origin": "1300 540 0", "visible": True, "text": "WE", "font": "fonts/mono.ttf",
                    "pointsize": 140.0, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left",
                    "verticalalign": "center", "padding": 0, "size": "500 300"})
    for i in range(len(cases)):
        objects.append({"id": 30 + i, "name": "out%d" % i, "origin": "10 %d 0" % (1040 - i * 40), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": {"script": TEXT % i, "value": "-"},
                        "font": "fonts/mono.ttf", "pointsize": 7.0, "color": "1 1 1", "alpha": 1.0,
                        "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "1800 40"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False, "ambientcolor": "0.2 0.2 0.2",
                           "skylightcolor": "0.3 0.3 0.3"},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)
    for i, case in enumerate(cases):
        print('%02d %s' % (i if only is None else only, case))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)

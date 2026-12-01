#!/usr/bin/env python3
"""engine.requestFeatures in live Wallpaper Engine and in this engine (scenescript64 sub_181659270): global scope only, one
number argument, anything else throws.

    request_features.py make <outdir>

The script calls it with several arguments at its top level and again from update(); text lines show `ok` or `throw <message>`.
"""
import json, os, shutil, sys

HOST = """
'use strict';
const top = [];
function attempt(label, f) {
  try { f(); top.push(label + ' ok'); } catch (e) { top.push(label + ' throw ' + String(e).slice(0, 50)); }
}
attempt('top 1', () => engine.requestFeatures(1));
attempt('top 0', () => engine.requestFeatures(0));
attempt('top 2.5', () => engine.requestFeatures(2.5));
attempt('top str', () => engine.requestFeatures('8'));
attempt('top none', () => engine.requestFeatures());
attempt('top null', () => engine.requestFeatures(null));
attempt('top true', () => engine.requestFeatures(true));
let frames = 0;
export function update(value) {
  if (++frames === 3) {
    const lines = top.slice();
    try { engine.requestFeatures(1); lines.push('update 1 ok'); } catch (e) { lines.push('update 1 throw ' + String(e).slice(0, 50)); }
    shared.lines = lines;
  }
  return value;
}
"""
TEXT = """
'use strict';
export function update(value) { return (shared.lines && shared.lines[%d]) || '-'; }
"""


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "requestFeatures", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = [{"id": 1, "name": "img", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0.05 0.05 0.08", "alpha": 1.0, "visible": True},
               {"id": 9, "name": "probe", "origin": "0 0 0", "visible": {"script": HOST, "value": True}},
               {"id": 60, "name": "mark", "origin": "1500 540 0", "visible": True, "text": "WE", "font": "fonts/mono.ttf",
                "pointsize": 140.0, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left",
                "verticalalign": "center", "padding": 0, "size": "500 300"}]
    for i in range(8):
        objects.append({"id": 30 + i, "name": "out%d" % i, "origin": "10 %d 0" % (1040 - i * 40), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": {"script": TEXT % i, "value": "-"},
                        "font": "fonts/mono.ttf", "pointsize": 7.0, "color": "1 1 1", "alpha": 1.0,
                        "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "1300 40"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False, "ambientcolor": "0.2 0.2 0.2",
                           "skylightcolor": "0.3 0.3 0.3"},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        sys.exit(__doc__)

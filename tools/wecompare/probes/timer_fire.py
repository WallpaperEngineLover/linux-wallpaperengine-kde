#!/usr/bin/env python3
"""When timers fire in live Wallpaper Engine and in this engine: order, delay granularity, callback arguments, nesting,
clearing from inside a callback, interval repeat counts.

    timer_fire.py make <outdir>

Everything is scheduled in the third update; each callback appends `<name> <frames since scheduling>` (frames counted in
update calls) to the list the text layers show. Compare the order and the counts (the rigs run at 15 fps).
"""
import json, os, shutil, sys

HOST = """
'use strict';
let frames = 0;
let start = 0;
const log = [];
const note = (name, extra) => log.push(name + ' f' + (frames - start) + (extra === undefined ? '' : ' ' + extra));
let intervalFires = 0;
export function update(value) {
  frames++;
  if (frames === 3) {
    start = frames;
    engine.setTimeout(() => note('T100'), 100);
    engine.setTimeout(() => note('T0'), 0);
    engine.setTimeout(() => note('T50'), 50);
    engine.setTimeout(() => note('Tneg'), -5);
    engine.setTimeout(() => note('Tnone'));
    engine.setTimeout((a, b) => note('Targs', [a, b].join()), 10, 'x', 'y');
    engine.setTimeout(() => { note('Tnest'); engine.setTimeout(() => note('Tnested0'), 0); }, 20);
    const c = engine.setTimeout(() => note('Tcleared'), 300);
    engine.setTimeout(() => { note('Tclearer', String(c())); }, 100);
    const h = engine.setInterval(() => { intervalFires++; note('I' + intervalFires); if (intervalFires === 3) h(); }, 200);
    let n = 0;
    const g = engine.setInterval(function () { n++; if (n === 2) { g(); note('Iself'); } }, 100);
    engine.setTimeout(() => { throw new Error('boom'); }, 30);
    engine.setTimeout(() => note('Tafterthrow'), 40);
    engine.setTimeout(() => note('Tthis', typeof this), 15);
  }
  if (frames > 3) shared.lines = log.slice();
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
    json.dump({"file": "scene.json", "type": "scene", "title": "timer fire", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = [{"id": 90, "name": "mark", "origin": "1500 540 0", "visible": True, "text": "WE", "font": "fonts/mono.ttf",
                "pointsize": 140.0, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left",
                "verticalalign": "center", "padding": 0, "size": "500 300"},
               {"id": 9, "name": "probe", "origin": "0 0 0", "visible": {"script": HOST, "value": True}}]
    for i in range(26):
        objects.append({"id": 30 + i, "name": "out%d" % i, "origin": "10 %d 0" % (1060 - i * 38), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": {"script": TEXT % i, "value": "-"},
                        "font": "fonts/mono.ttf", "pointsize": 6.5, "color": "1 1 1", "alpha": 1.0,
                        "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "1000 36"})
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

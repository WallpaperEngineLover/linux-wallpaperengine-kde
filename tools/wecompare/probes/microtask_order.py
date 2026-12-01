#!/usr/bin/env python3
"""Microtask and promise timing in live Wallpaper Engine and in this engine, and what a promise returned by a property
script does.

    microtask_order.py make <outdir>

The third update schedules promise reactions, async functions and timers; each appends `<name> f<frames since>` to the
list the text layers show, `end` marks the end of that update call. Three more text layers use an async update, a
promise returning update and a thenable returning update. Compare the order and the frame counts.
"""
import json, os, shutil, sys

HOST = """
'use strict';
let frames = 0;
let start = 0;
const log = [];
const note = (name, extra) => log.push(name + ' f' + (frames - start) + (extra === undefined ? '' : ' ' + extra));
export function update(value) {
  frames++;
  if (frames === 3) {
    start = frames;
    note('sync1');
    Promise.resolve().then(() => note('then1')).then(() => note('then2'));
    engine.setTimeout(() => note('timeout0'), 0);
    (async () => { note('async-start'); await null; note('async-after1'); await new Promise((r) => r()); note('async-after2'); })();
    note('sync2');
    new Promise((resolve) => { note('executor'); resolve(); }).then(() => note('then3'));
    Promise.reject(new Error('x')).catch(() => note('catch1'));
    Promise.all([1, Promise.resolve(2)]).then((v) => note('all', v.join()));
    Promise.resolve().then(() => { throw new Error('in then'); }).catch((e) => note('caught', e.message)).finally(() => note('finally'));
    Promise.resolve().then(() => note('then4')).then(() => Promise.resolve().then(() => note('nested')));
    Promise.reject(new Error('unhandled'));
    typeof queueMicrotask === 'function' && queueMicrotask(() => note('qm'));
    engine.setTimeout(() => { note('timeout1'); Promise.resolve().then(() => note('then-in-timeout')); }, 20);
    engine.setTimeout(() => note('timeout2'), 20);
    note('sync3');
    shared.endState = log.length;
  }
  if (frames === 3) note('end');
  if (frames > 3) shared.lines = log.slice();
  return value;
}
"""
ASYNC = """
'use strict';
export async function update(value) { return 'async'; }
"""
PROMISE = """
'use strict';
export function update(value) { return Promise.resolve('prom'); }
"""
THENABLE = """
'use strict';
export function update(value) { return { then(r) { r('thenable'); } }; }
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
    for k, script in enumerate((ASYNC, PROMISE, THENABLE)):
        objects.append({"id": 70 + k, "name": "p%d" % k, "origin": "1000 %d 0" % (500 - k * 40), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": {"script": script, "value": "-"},
                        "font": "fonts/mono.ttf", "pointsize": 6.5, "color": "1 1 1", "alpha": 1.0,
                        "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "500 36"})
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

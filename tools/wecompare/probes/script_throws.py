#!/usr/bin/env python3
"""What a script still does after one of its functions threw: one text line per case, the same in live WE and in ours.

    script_throws.py make <outdir>

Every case is a script on the alpha of a layer of its own. An export that throws (init, update, applyUserProperties) is never
called again, the script's other exports, its timers and the other scripts go on; an error in a timer stops nothing.
Compare with line_diff.py.
"""
import json
import os
import subprocess
import sys

HEAD = "'use strict';\nlet n = 0, ticks = 0;\nconst say = t => { shared.lines = shared.lines || {}; shared.lines[%d] = t; };\n"
COUNT = "n++; say('update ' + (n > 60 ? 'runs' : n > 30 ? 'some' : 'few'));"
CASES = [
    ('nothing throws', "export function update(v) { " + COUNT + " return v; }"),
    ('update throws once', "export function update(v) { " + COUNT + " if (n === 20) null.x; return v; }"),
    ('update throws first', "export function update(v) { n++; say('called ' + (n > 1 ? 'again' : 'once')); throw new Error('x'); }"),
    ('init throws', "export function init(v) { null.x; }\nexport function update(v) { " + COUNT + " return v; }"),
    ('applyUserProperties throws',
     "export function applyUserProperties(p) { null.x; }\nexport function update(v) { " + COUNT + " return v; }"),
    ('timer throws', "export function init(v) { engine.setInterval(() => { ticks++; null.x; }, 50); return v; }\n"
     "export function update(v) { n++; say('update ' + (n > 60 ? 'runs' : 'few') + ', timer ' + (ticks > 9 ? 'runs' : ticks)); return v; }"),
    ('update throws, timer', "export function init(v) { engine.setInterval(() => { ticks++; "
     "say('timer ' + (ticks > 40 ? 'runs' : 'few')); }, 50); return v; }\n"
     "export function update(v) { if (++n === 5) null.x; return v; }"),
    ('caught', "export function update(v) { " + COUNT + " try { null.x; } catch (e) { } return v; }"),
]
TEXT = "'use strict';\nexport function update(v) { return '%s: ' + ((shared.lines && shared.lines[%d]) || '-'); }"


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    subprocess.run(['cp', assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf'], check=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "script throws", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = []
    for i, (name, code) in enumerate(CASES):
        objects.append({"id": 10 + i, "name": "case%d" % i, "image": "models/util/solidlayer.json", "size": "20 20",
                        "origin": "%d 40 0" % (1000 + 30 * i), "color": "0.2 0.2 0.3", "visible": True,
                        "alpha": {"script": HEAD % i + code, "value": 1.0}})
    for i, (name, code) in enumerate(CASES):
        objects.append({"id": 50 + i, "name": "line%d" % i, "origin": "10 %d 0" % (1040 - i * 50), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": {"script": TEXT % (name, i), "value": "-"},
                        "font": "fonts/mono.ttf", "pointsize": 8, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left",
                        "verticalalign": "center", "padding": 0, "size": "1500 44"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        sys.exit(__doc__)

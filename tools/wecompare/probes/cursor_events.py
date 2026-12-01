#!/usr/bin/env python3
"""The event object scripts get in cursorEnter / cursorLeave / cursorMove / cursorDown / cursorUp / cursorClick, in live WE
and in this engine.

    cursor_events.py make <outdir>        writes the scene
    cursor_events.py plan we|ours         the pointer plan: `wine/we_cursor.sh`'s argument, or ours' LWE_HEADLESS_CURSOR_PATH

A solid layer `tgt` (500x300 at 960,540) has a script on its alpha that exports the six handlers; each writes a line into
the text layers o0..o5 (its own members, button, world and local position, hitBox, how many times it ran, the argument count).
Run WE with `we_cursor.sh <scene> <out> "$(cursor_events.py plan we)"` and look at the last grab, this engine with
`LWE_HEADLESS_CURSOR_PATH="$(cursor_events.py plan ours)" LWE_WORKSHOP_DIR=<root> render_ours.sh <out> <name>`.
"""
import json
import os
import shutil
import sys

SCRIPT = """'use strict';
const count = {};
const num = (n) => typeof n === 'number' ? n.toFixed(2) : String(n);
const vec = (v) => v === undefined ? 'undef' : v === null ? 'null' : typeof v === 'object' ? [v.x, v.y, v.z, v.w].filter(n => n !== undefined).map(num).join('/') + ':' + (v.constructor && v.constructor.name) : String(v);
function show(i, name, e, argc) {
  count[name] = (count[name] || 0) + 1;
  let text;
  try {
    text = name + ' n=' + count[name] + ' argc=' + argc + ' keys=' + Object.getOwnPropertyNames(e).sort().join(',') + ' b=' + e.button + ' w=' + vec(e.worldPosition) + ' l=' + vec(e.localPosition) + ' h=' + e.hitBox;
  } catch (x) {
    text = name + ' THROW ' + x.message;
  }
  thisScene.getLayer('o' + i).text = text;
}
let frames = 0;
const moveFrames = [];
const moveTimes = [];
export function update(value) { frames++; return value; }
export function cursorEnter(e) { show(0, 'enter', e, arguments.length); }
export function cursorLeave(e) { show(1, 'leave', e, arguments.length); }
export function cursorMove(e) {
  show(2, 'move', e, arguments.length);
  moveFrames.push(frames);
  moveTimes.push(engine.runtime);
  thisScene.getLayer('o6').text = 'frames ' + moveFrames.slice(-12).join(',');
  thisScene.getLayer('o7').text = 'times ' + moveTimes.slice(-8).map(t => t.toFixed(2)).join(',') + ' ft=' + engine.frametime.toFixed(4);
}
export function cursorDown(e) { show(3, 'down', e, arguments.length); }
export function cursorUp(e) { show(4, 'up', e, arguments.length); }
export function cursorClick(e) { show(5, 'click', e, arguments.length); }
"""

STEPS = [(0.1, 0.1, ''), (0.5, 0.5, ''), (0.55, 0.52, ''), (0.55, 0.52, 'd'), (0.55, 0.52, 'u'), (0.45, 0.45, 'c'),
         (0.9, 0.9, '')]


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "cursor events", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    solid = "models/util/solidlayer.json"
    objects = [{"id": 1, "name": "bg", "image": solid, "size": "1920 1080", "origin": "960 540 0", "color": "0.05 0.05 0.08",
                "alpha": 1.0, "visible": True},
               {"id": 2, "name": "tgt", "image": solid, "size": "500 300", "origin": "960 540 0", "color": "0.2 0.4 0.2",
                "alpha": {"value": 1.0, "script": SCRIPT, "scriptproperties": {}}, "visible": True}]
    for i in range(8):
        objects.append({"id": 30 + i, "name": "o%d" % i, "origin": "10 %d 0" % (1040 - i * 60), "visible": True,
                        "text": "-", "font": "fonts/mono.ttf", "pointsize": 7.0, "color": "1 1 1", "alpha": 1.0,
                        "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "1500 50"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def plan(kind):
    if kind == 'we':
        return ' '.join('%d,%d%s' % (4 + fx * 1916, 30 + fy * 1050, ',' + b if b else '') for fx, fy, b in STEPS)
    # a held button stays down until the next point without `d`; a click is a press and a release at one place
    points, t = [], 1.0
    for fx, fy, b in STEPS:
        y = 1 - fy
        if b == 'c':
            points.append('%.1f:%.5f,%.5f,d' % (t, fx, y))
            t += 0.5
            points.append('%.1f:%.5f,%.5f' % (t, fx, y))
        else:
            points.append('%.1f:%.5f,%.5f%s' % (t, fx, y, ',d' if b == 'd' else ''))
        t += 0.5
    return ';'.join(points)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'plan':
        print(plan(sys.argv[2]))
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
"""WE 2.9 clocks as scripts see and move them, one text line per answer, compared with line_diff.py:

    clock_calls.py make <outdir> <case>

    timeofday   property animations of "mode": "timeofday" (own keys, linked to a global entry, a rate of 0.5): how far the
                frame is from the time of day, and what pause / play / setFrame / stop do
    rate        the "rate" option of property animations: frames per second of scene time, and after a script wrote it
    linked      a camera path entry linked to a global animation: the entry's calls, seen on the entry and on a property
                animation of the same global clock
    linkedday   the same with a global entry of mode timeofday
    entryrate   camera entries with a rate of their own, linked (the global one counts) and not
    missing     a property and a camera entry linked to a global animation that is not there
    linkevents  the events of a linked property and of the global animation itself: which arrive, and the event object
    calls       camera entries with clocks of their own: playPath, play, reset, restart, skipPath with a queued entry
    spaces      text values with spaces in front, behind and on later lines, plain (left) and from a script (right)
"""
import json
import os
import shutil
import sys

ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
LINES = 34
LOG_LINE = "'use strict';\nexport function update(value) { return (shared.log || [])[%d] || '-'; }\n"
HEAD = """'use strict';
const log = shared.log || (shared.log = []);
const say = (...parts) => log.push(parts.join(' '));
const attempt = call => { try { return String(call()); } catch (e) { return 'THROW ' + e.message; } };
let n = 0;
"""
DAY = HEAD + """
export function update(value) {
  n++;
  const a = thisObject.getAnimation();
  const off = () => { let d = a.getFrame() / a.frameCount - engine.timeOfDay; d -= Math.round(d); return Math.abs(d) < 0.00002 ? 'day' : d.toFixed(4); };
  if (n === 5) say('%(name)s', a.isPlaying(), a.rate, a.frameCount, a.fps, a.duration.toFixed(3), off());
  if (n === 6) { a.pause(); say('%(name)s pause', a.isPlaying(), off()); }
  if (n === 12) { say('%(name)s later', a.isPlaying(), off()); a.setFrame(5); say('%(name)s setFrame', off()); }
  if (n === 18) { say('%(name)s later', off()); a.stop(); say('%(name)s stop', a.isPlaying(), off()); a.play(); say('%(name)s play', a.isPlaying(), off()); }
  if (n === 24) { a.rate = 3; say('%(name)s rate', a.rate, off()); }
  if (n === 30) say('%(name)s end', a.isPlaying(), off());
  return value;
}"""
RATE = HEAD + """
let time = 0, frame = 0;
export function update(value) {
  n++;
  const a = thisObject.getAnimation();
  const speed = () => ((a.getFrame() - frame) / (engine.runtime - time)).toFixed(1);
  if (n === 5 || n === 30 || n === 55 || n === 80) {
    if (n > 5) say('%(name)s', a.rate, speed(), a.isPlaying());
    if (n === 30) a.rate = 2;
    if (n === 55) a.rate = -1;
    time = engine.runtime; frame = a.getFrame();
  }
  return value;
}"""
CAMERA = HEAD + """
const steps = ['pause', 'play', 'setFrame', 'stop', 'play', 'reset', 'restart', 'pause', 'restart'];
let last = 0;
export function update(value) {
  n++;
  const e = thisLayer.getCurrentPath();
  const g = shared.animation;
  const seen = () => attempt(() => e.isPlaying()) + ' ' + Math.round(e.getFrame()) + ' | ' + g.isPlaying() + ' ' + Math.round(g.getFrame());
  if (n === 5) say(e.name, e.clockSource, e.rate, e.frameCount, e.fps, e.duration.toFixed(3), e.visible, attempt(() => e.getAnimation()));
  if (n >= 10 && n %% 10 === 0 && n / 10 <= steps.length) {
    const step = steps[n / 10 - 1];
    say(n / 10, step, 'before', e.isPlaying(), g.isPlaying(), Math.abs(e.getFrame() - last) > 0.01 ? 'moving' : 'still',
        Math.abs(e.getFrame() - g.getFrame()) < 0.01 ? 'same' : 'apart');
    const answer = attempt(() => step === 'setFrame' ? e.setFrame(200) : e[step]());
    const at = f => f < 60 ? 'low' : f > 150 ? 'high' : 'middle';
    say('   after', answer, e.isPlaying(), at(e.getFrame()), '|', g.isPlaying(), at(g.getFrame()));
  }
  if (n === 100) say('end', e.isPlaying(), g.isPlaying(), Math.abs(e.getFrame() - last) > 0.01 ? 'moving' : 'still');
  last = e.getFrame();
  return value;
}"""
ENTRY = HEAD + """
let time = 0, frame = 0;
export function update(value) {
  n++;
  const e = thisLayer.getCurrentPath();
  if (n === 5) { time = engine.runtime; frame = e.getFrame(); }
  if (n === 30) say(e.name, e.clockSource, e.rate, ((e.getFrame() - frame) / (engine.runtime - time)).toFixed(1));
  if (n === 31) thisLayer.playPath('B');
  if (n === 36) { time = engine.runtime; frame = e.getFrame(); }
  if (n === 60) say(e.name, e.clockSource, e.rate, ((e.getFrame() - frame) / (engine.runtime - time)).toFixed(1));
  return value;
}"""

MISSING = HEAD + """
export function update(value) {
  n++;
  const a = %(object)s;
  const seen = () => [a.isPlaying(), a.getFrame(), a.frameCount, a.fps, a.duration, a.rate].join(' ');
  if (n === 5) say('%(name)s', a === null ? 'null' : a === undefined ? 'undefined' : seen());
  if (n === 6 && a) { a.setFrame(5); a.play(); say('%(name)s', seen()); }
  if (n === 8 && a) { a.stop(); a.rate = 2; say('%(name)s', seen()); }
  return value;
}"""
EVENTS = HEAD + """
export function update(value) { return value; }
export function animationEvent(event, value) {
  if (n++ < 6) say('%(name)s', JSON.stringify(event));
  return value;
}"""
CALLS = HEAD + """
const at = e => { const f = e.getFrame(); return f < 1 ? 'start' : f < 60 ? 'low' : f > 150 ? 'high' : 'middle'; };
const now = () => { const e = thisLayer.getCurrentPath(); return e ? e.name + ' ' + at(e) + ' ' + e.isPlaying() : String(e); };
const path = i => thisLayer.getPath(i);
export function update(value) {
  n++;
  const step = (k, name, call) => { if (n === k) { const answer = attempt(call); say(name, answer, '|', now()); } if (n === k + 5) say('later', now()); };
  step(10, 'A.setFrame', () => path(0).setFrame(200));
  step(20, 'playPath A', () => thisLayer.playPath('A'));
  step(30, 'A.pause', () => path(0).pause());
  step(40, 'A.reset', () => path(0).reset());
  step(50, 'playPath A', () => thisLayer.playPath('A'));
  step(60, 'playPath C', () => thisLayer.playPath('C'));
  step(70, 'C.setFrame', () => path(2).setFrame(200));
  step(80, 'C.reset', () => path(2).reset());
  step(90, 'C.restart', () => path(2).restart());
  step(100, 'A, queue B', () => { path(0).setFrame(100); thisLayer.playPath('A'); return thisLayer.queuePath('B'); });
  step(110, 'skip', () => thisLayer.skipPath());
  step(140, 'A.play', () => path(0).play());
  step(150, 'C.play', () => path(2).play());
  step(160, 'A.restart', () => path(0).restart());
  return value;
}"""
SPACES = ['   three spaces', '\ttab', 'end   |', '   ', 'first\n   second', '   first\nsecond', '\u00a0\u00a0nbsp', '\n   after an empty line']


def keys(a, b, length):
    return [{"frame": 0, "value": a}, {"frame": length, "value": b}]


def spin(options, length=60, **extra):
    return {"c0": keys(0, 0, length), "c1": keys(0, 0, length), "c2": keys(0, 6.2831853, length),
            "options": dict({"fps": 30, "length": length, "mode": "loop", "wraploop": False}, **options), **extra}


def entry(name, options, linked):
    flat = [{"frame": 0, "value": 0.0}, {"frame": 300, "value": 0.0}]
    result = {"name": name, "id": name.lower(), "visible": True,
              "options": dict({"fps": 30.0, "length": 300, "mode": "loop", "wraploop": False}, **options),
              "eye": {"c0": flat, "c1": flat, "c2": [{"frame": 0, "value": 900.0}, {"frame": 300, "value": 900.0}]},
              "center": {"c0": flat, "c1": flat, "c2": flat},
              "up": {"c0": flat, "c1": [{"frame": 0, "value": 1.0}, {"frame": 300, "value": 1.0}], "c2": flat}}
    if linked:
        result.update(scope="global", globalanimation=7)
    return result


def camera(out, entries, script):
    json.dump({"paths": entries}, open(out + '/cameras/sequence.json', 'w'), indent=1)
    return {"id": 90, "name": "cam", "camera": "default", "origin": "0 0 0", "angles": "0 0 0", "visible": True, "fov": 50.0,
            "zoom": {"value": 1.0, "script": script}, "queuemode": "sequential", "path": "cameras/sequence.json"}


def make(out, case):
    for sub in ('materials', 'models', 'fonts', 'cameras'):
        os.makedirs(out + '/' + sub, exist_ok=True)
    shutil.copy(ASSETS + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"passes": [{"shader": "genericimage2", "textures": ["util/white"], "blending": "translucent"}]},
              open(out + '/materials/white.json', 'w'))
    json.dump({"material": "materials/white.json", "width": 60, "height": 60}, open(out + '/models/white.json', 'w'))
    json.dump({"file": "scene.json", "type": "scene", "title": "clock " + case, "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    global_options = {"fps": 30, "length": 300, "mode": "loop", "wraploop": False}
    objects = []

    def square(name, animation, script, x):
        objects.append({"id": 10 + len(objects), "name": name, "image": "models/white.json", "origin": "%d 0 0" % x, "size": "60 60",
                        "visible": True, "angles": {"value": "0 0 0", "animation": animation, "script": script % {"name": name}}})

    linked = {"scope": "global", "globalanimation": 7, **{k: v for k, v in spin({}, 300).items()}}
    if case == 'timeofday':
        global_options["mode"] = "timeofday"
        square('own', spin({"mode": "timeofday"}), DAY, 500)
        square('linked', linked, DAY, 600)
        square('half', spin({"mode": "timeofday", "rate": 0.5}), DAY, 700)
    elif case == 'rate':
        global_options["rate"] = 0.5
        square('half', spin({"rate": 0.5}, 3000), RATE, 500)
        square('text', spin({"rate": "2"}, 3000), RATE, 600)
        square('linked', dict(linked, options=dict(linked["options"], rate=4)), RATE, 700)
    elif case == 'missing':
        square('property', dict(linked, globalanimation=8), MISSING.replace('%(object)s', 'thisObject.getAnimation()'), 500)
        path = [dict(entry('A', {}, True), globalanimation=8), entry('B', {}, False)]
        objects.append(camera(out, path, MISSING.replace('%(object)s', 'thisLayer.getPath(0)') % {"name": "entry"}))
    elif case == 'linkevents':
        global_options["events"] = [{"frame": 15, "name": "global"}]
        own = dict(linked["options"], events=[{"frame": 20, "name": "own"}, {"frame": 290, "name": "late"}])
        square('linked', dict(linked, options=own), EVENTS, 500)
        square('silent', linked, EVENTS, 600)
    elif case == 'calls':
        path = [entry('A', {}, False), entry('B', {"length": 15, "mode": "single"}, False), entry('C', {"startpaused": True}, False)]
        objects.append(camera(out, path, CALLS))
    elif case == 'spaces':
        for i, text in enumerate(SPACES):
            scripted = {"value": "-", "script": "export function update() { return %s; }" % json.dumps(text)}
            for column, value in enumerate((text, scripted)):
                objects.append({"id": 200 + 2 * i + column, "name": "space%d%d" % (i, column), "visible": True, "text": value,
                                "origin": "%d %d 0" % (-720 + 640 * column, 350 - 90 * i), "font": "fonts/mono.ttf", "pointsize": 6,
                                "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left", "verticalalign": "center", "padding": 0,
                                "size": "800 48"})
    else:
        share = "'use strict';\nexport function update(value) { shared.animation = thisObject.getAnimation(); return value; }"
        if case == 'linkedday':
            global_options["mode"] = "timeofday"
        if case == 'entryrate':
            global_options["rate"] = 0.5
        objects.append({"id": 9, "name": "shared", "image": "models/white.json", "origin": "500 0 0", "size": "60 60", "visible": True,
                        "angles": {"value": "0 0 0", "animation": linked, "script": share}})
        if case == 'entryrate':
            entries, script = [entry('A', {"rate": 4}, True), entry('B', {"rate": 0.25}, False)], ENTRY
        else:
            entries, script = [entry('A', {}, True)], CAMERA
        json.dump({"paths": entries}, open(out + '/cameras/sequence.json', 'w'), indent=1)
        objects.append({"id": 90, "name": "cam", "camera": "default", "origin": "0 0 0", "angles": "0 0 0", "visible": True, "fov": 50.0,
                        "zoom": {"value": 1.0, "script": script % () if case != 'entryrate' else script}, "queuemode": "sequential",
                        "path": "cameras/sequence.json"})
    for i in range(0 if case == 'spaces' else LINES):
        objects.append({"id": 100 + i, "name": "line%d" % i, "origin": "%d %d 0" % (-720 + 640 * (i // 17), 390 - 48 * (i % 17)), "visible": True,
                        "text": {"script": LOG_LINE % i, "value": "-"}, "font": "fonts/mono.ttf", "pointsize": 6, "color": "1 1 1",
                        "alpha": 1.0, "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "800 48"})
    json.dump({"version": 3, "camera": {"center": "0 0 0", "eye": "0 0 900", "up": "0 1 0"},
               "general": {"orthogonalprojection": None, "fov": 50.0, "nearz": 1.0, "farz": 10000.0, "clearcolor": "0.1 0.1 0.3",
                           "bloom": False, "cameraparallax": False, "camerafade": False},
               "globalanimations": [{"id": 7, "name": "clock", "options": global_options}], "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

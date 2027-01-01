#!/usr/bin/env python3
"""WE 2.9 camera path entries linked to a global animation ("options": {"scope": "global", "globalanimation": id}): the
entry plays its own tracks on the global player's clock. A perspective scene: the camera slides along x (eye and centre
together) and a marker image slides the same way through an "origin" animation linked to the same global entry, so the
marker stays in the middle of the picture whatever the capture time when both follow the global clock.

    camera_global.py make <outdir> <case>
    camera_global.py read <png> [--we]

    follow   global loop, rate 0.5, 60 frames: entry A linked, the marker linked; a camera on its own clock would drift
    own      the same but entry A is not linked (its own clock at rate 1): the marker drifts off the middle
    single   global single, 30 frames: A linked, then B (a still pose further up) once the global clock has stopped
    events   global single, 30 frames: A linked with events on frames 0, 10 and 30, then B; the picture lists what the
             camera's script got (cameraEvent types with their path, animationEvent names)
    events_loop   the same with a looping global clock and only A
    events_own    only A, looping on its own clock
    switch   the camera "cam" with path A, a second one "two" with path C that shows after 1 s and hides after 2 s
    property an image's origin animation (loop, 30 frames) with events on 0, 10 and 30
    late     A on its own clock for 30 frames, then B linked to a global single of 60 frames with events on 10 and 40
    (f<n>: the entry's "events", o<n>: its options' "events")
"""
import json
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
SLIDE = [{"frame": 0, "value": -300.0}, {"frame": 60, "value": 300.0}]
CASES = ['follow', 'own', 'single', 'events', 'events_loop', 'events_own', 'switch', 'property', 'late']
EVENT_LOG = """'use strict';
const log = shared.log || (shared.log = []);
export function update(value) { return value; }
export function cameraEvent(event) { if (log.length < 14) log.push(event.type + ':' + (event.path || thisLayer.name)); }
export function animationEvent(event) { if (log.length < 14) log.push('ev:' + event.name); }
"""
LOG_LINE = """'use strict';
export function update(value) { return (shared.log || [])[%d] || '-'; }
"""


def constant(value, frames=60):
    return [{"frame": 0, "value": value}, {"frame": frames, "value": value}]


def entry(name, linked, mode='loop', length=60):
    options = {"fps": 30.0, "length": length, "mode": mode, "wraploop": False}
    result = {"name": name, "id": name.lower(), "visible": True, "options": options,
              "eye": {"c0": SLIDE, "c1": constant(0.0), "c2": constant(900.0)},
              "center": {"c0": SLIDE, "c1": constant(0.0), "c2": constant(0.0)},
              "up": {"c0": constant(0.0), "c1": constant(1.0), "c2": constant(0.0)}}
    if linked:
        result.update(scope="global", globalanimation=7)
    return result


def still(name):
    return {"name": name, "id": name.lower(), "visible": True,
            "options": {"fps": 30.0, "length": 15, "mode": "loop", "wraploop": False},
            "eye": {"c0": constant(0.0, 15), "c1": constant(400.0, 15), "c2": constant(900.0, 15)},
            "center": {"c0": constant(0.0, 15), "c1": constant(400.0, 15), "c2": constant(0.0, 15)},
            "up": {"c0": constant(0.0, 15), "c1": constant(1.0, 15), "c2": constant(0.0, 15)}}


def make(out, case):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    os.makedirs(out + '/materials', exist_ok=True)
    os.makedirs(out + '/models', exist_ok=True)
    json.dump({"passes": [{"shader": "genericimage2", "textures": ["util/white"], "blending": "translucent"}]},
              open(out + '/materials/white.json', 'w'))
    json.dump({"material": "materials/white.json", "width": 60, "height": 60}, open(out + '/models/white.json', 'w'))
    json.dump({"file": "scene.json", "type": "scene", "title": "camera global " + case, "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    camera = {"id": 90, "name": "cam", "camera": "default", "origin": "0 0 0", "angles": "0 0 0", "visible": True,
              "fov": 50.0, "zoom": 1.0, "queuemode": "sequential", "path": "cameras/sequence.json"}
    options = {"fps": 30, "length": 60, "mode": "loop", "wraploop": False, "rate": 0.5}
    if case == 'follow':
        entries = [entry('A', True)]
    elif case == 'own':
        entries = [entry('A', False)]
    elif case == 'single':
        options = {"fps": 30, "length": 30, "mode": "single", "wraploop": False}
        entries = [entry('A', True), still('B')]
        camera['repeatsequence'] = False
    elif case.startswith('events'):
        options = {"fps": 30, "length": 30, "mode": "loop" if case == 'events_loop' else "single", "wraploop": False}
        linked = still('A')
        linked['events'] = [{"frame": f, "name": "f%d" % f} for f in (0, 10, 30)]
        linked['options'].update(length=30, events=[{"frame": f, "name": "o%d" % f} for f in (0, 10, 30)])
        if case != 'events_own':
            linked.update(scope="global", globalanimation=7)
        entries = [linked] if case != 'events' else [linked, still('B')]
        camera['repeatsequence'] = False
        camera['zoom'] = {"value": 1.0, "script": EVENT_LOG}
    elif case == 'late':
        options = {"fps": 30, "length": 60, "mode": "single", "wraploop": False}
        own, linked = still('A'), still('B')
        own['options'].update(length=30, mode='single')
        linked['options'].update(events=[{"frame": f, "name": "o%d" % f} for f in (10, 40)])
        linked.update(scope="global", globalanimation=7)
        entries = [own, linked, still('C')]
        camera['repeatsequence'] = False
        camera['zoom'] = {"value": 1.0, "script": EVENT_LOG}
    elif case in ('switch', 'property'):
        first = still('A')
        entries = [first]
        camera['zoom'] = {"value": 1.0, "script": EVENT_LOG}
        if case == 'property':
            camera = dict(camera, zoom=1.0)
    else:
        raise SystemExit('unknown case ' + case)
    os.makedirs(out + '/cameras', exist_ok=True)
    json.dump({"paths": entries}, open(out + '/cameras/sequence.json', 'w'), indent=1)
    marker = {"value": "0 0 10", "animation": {"scope": "global", "globalanimation": 7,
                                                "c0": SLIDE, "c1": constant(0.0), "c2": constant(10.0),
                                                "options": {"fps": 30, "length": 60, "mode": "loop", "wraploop": False}}}
    objects = [{"id": 10, "name": "bg", "image": "models/centurion 1080p.json", "origin": "0 0 -200", "size": "2400 1350",
                "visible": True},
               {"id": 11, "name": "marker", "image": "models/white.json", "origin": marker, "size": "60 60", "visible": True},
               camera]
    if case.startswith('events') or case in ('switch', 'property', 'late'):
        assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
        os.makedirs(out + '/fonts', exist_ok=True)
        shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
        objects = [camera]
        if case == 'switch':
            json.dump({"paths": [still('C')]}, open(out + '/cameras/two.json', 'w'), indent=1)
            objects.append(dict(camera, id=91, name='two', path='cameras/two.json', visible={
                "value": False, "script": "'use strict';\nexport function update(value) "
                                          "{ return engine.runtime > 1 && engine.runtime < 2; }\n"}))
        if case == 'property':
            objects.append({"id": 11, "name": "marker", "image": "models/white.json", "size": "60 60", "visible": True, "origin": {
                "value": "0 0 10", "script": EVENT_LOG, "animation": {
                    "c0": SLIDE, "c1": constant(0.0), "c2": constant(10.0),
                    "options": {"fps": 30, "length": 30, "mode": "loop", "wraploop": False,
                                "events": [{"frame": f, "name": "p%d" % f} for f in (0, 10, 30)]}}}})
        for i in range(14):
            objects.append({"id": 20 + i, "name": "line%d" % i, "origin": "%d %d 0" % (-600 + 640 * (i // 7), 690 - 90 * (i % 7)),
                            "visible": True, "text": {"script": LOG_LINE % i, "value": "-"}, "font": "fonts/mono.ttf",
                            "pointsize": 12, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left",
                            "verticalalign": "center", "padding": 0, "size": "620 80"})
    general = {"orthogonalprojection": None, "fov": 50.0, "nearz": 1.0, "farz": 10000.0, "clearcolor": "0.1 0.1 0.3",
               "bloom": False, "cameraparallax": False, "camerafade": False}
    json.dump({"version": 3, "camera": {"center": "0 0 0", "eye": "0 0 900", "up": "0 1 0"}, "general": general,
               "globalanimations": [{"id": 7, "name": "slide", "options": options}],
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(path, we):
    im = Image.open(path).convert('L')
    if we:
        im = im.crop((4, 30, 1924, 1088))
    a = np.asarray(im.resize((1920, 1058)))
    ys, xs = np.nonzero(a > 250)
    if len(xs) < 100:
        print('marker missing')
        return
    print('marker centre %.0f %.0f (picture centre 960 529), %d px' % (xs.mean(), ys.mean(), len(xs)))


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) in (3, 4) and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

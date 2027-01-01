#!/usr/bin/env python3
"""WE 2.9 camera layer sequences: a camera layer plays the entries of its "path" file, each entry a constant pose so the
picture says which one is showing. For live WE 2.9 (WE_INSTALL=we29) and this engine; a frame a few seconds after the
load is compared.

    camera_sequence.py list
    camera_sequence.py make <outdir> <case>

    finish    repeatsequence off, sequential A (0.5 s) then B (0.5 s): the sequence finishes and holds B
    disable   the same with disableaftercompletion: the camera turns itself off, the scene camera (C) shows
    play      A loops forever, the camera's script calls playPath ("C") in init: C shows
    events    repeatsequence off, A then B; on allpathscompleted a script plays A again: A shows
    repeat    repeatsequence on, A loops forever after B: sequential B (0.5 s, single) then A for good
"""
import json
import os
import subprocess
import sys

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
POSES = {'A': "0 200 1200", 'B': "500 100 700", 'C': "-400 300 1000"}
SPEC = [("0 0 -400", "0 0 0", "1 1 1", 1200), ("-500 0 0", "0 30 0", "1 1 1", 600), ("500 0 0", "0 -30 10", "1 1 1", 600),
        ("0 300 200", "40 0 0", "1 1 1", 500), ("-300 -250 300", "0 0 25", "1 1 1", 400), ("350 -250 100", "20 20 20", "1.3 0.8 1", 400)]
CASES = ['finish', 'disable', 'play', 'events', 'repeat']


def constant(value):
    return [{"frame": 0, "value": value}, {"frame": 15, "value": value}]


def entry(name, mode, frames=15):
    eye = [float(v) for v in POSES[name].split()]
    return {"name": name, "id": name.lower(), "visible": True,
            "options": {"fps": 30.0, "length": frames, "mode": mode, "wraploop": False},
            "eye": {"c%d" % i: constant(eye[i]) for i in range(3)},
            "center": {"c%d" % i: constant(0.0) for i in range(3)},
            "up": {"c0": constant(0.0), "c1": constant(1.0), "c2": constant(0.0)}}


def camera_script(body):
    return "export function update(value) { return value; }\n" + body


def make(out, case):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "camera sequence " + case, "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    camera = {"id": 90, "name": "cam", "camera": "default", "origin": "0 0 0", "angles": "0 0 0", "visible": True,
              "fov": 50.0, "zoom": 1.0, "queuemode": "sequential", "path": "cameras/sequence.json"}
    if case in ('finish', 'disable'):
        entries = [entry('A', 'single'), entry('B', 'single')]
        camera.update(repeatsequence=False, disableaftercompletion=case == 'disable')
    elif case == 'play':
        entries = [entry('A', 'loop'), entry('B', 'single'), entry('C', 'loop')]
        camera['zoom'] = {"value": 1.0, "script": camera_script("export function init() { thisLayer.playPath('C'); }\n")}
    elif case == 'events':
        entries = [entry('A', 'single'), entry('B', 'single')]
        camera.update(repeatsequence=False)
        camera['zoom'] = {"value": 1.0, "script": camera_script(
            "export function cameraEvent(event) { if (event.type === 'allpathscompleted') thisLayer.playPath('A'); }\n")}
    elif case == 'repeat':
        entries = [entry('B', 'single'), entry('A', 'loop')]
    else:
        raise SystemExit('unknown case ' + case)
    os.makedirs(out + '/cameras', exist_ok=True)
    json.dump({"paths": entries}, open(out + '/cameras/sequence.json', 'w'), indent=1)
    objects = []
    for i, (origin, angles, scale, size) in enumerate(SPEC):
        objects.append({"id": 10 + i, "name": "p%d" % i, "image": "models/centurion 1080p.json", "origin": origin, "angles": angles,
                        "scale": scale, "size": "%d %d" % (size, size * 9 // 16), "alpha": 1.0, "color": "1 1 1", "visible": True})
    objects.append(camera)
    general = {"orthogonalprojection": None, "fov": 50.0, "nearz": 1.0, "farz": 10000.0, "clearcolor": "0.1 0.1 0.3", "bloom": False,
               "cameraparallax": False, "camerafade": False}
    json.dump({"version": 3, "camera": {"center": "0 0 0", "eye": POSES['C'], "up": "0 1 0"}, "general": general,
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if sys.argv[1:2] == ['list']:
        print(' '.join(CASES))
    elif len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

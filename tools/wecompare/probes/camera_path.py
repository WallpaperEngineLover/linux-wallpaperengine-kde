#!/usr/bin/env python3
"""Camera paths (`camera.paths`, a file with `paths` of `transforms`), their `timestamp` keys, several paths one after the other and
`camerafade`, in live WE and in this engine.

    camera_path.py list
    camera_path.py make <outdir> <case>

The scene is the perspective scene of persp_scene.py (six layers at different depths, fov 50) and the camera moves between keys at very different
eyes, so the picture says which key it is at. Time driven and not compared at one instant: run it through `sweep/scene_dirs_sweep.sh` (live WE
frames about 4 s after the load, ours scanned over time by phase_scan.py) and look at the best difference:
    timestamps   three keys at 0, 1 and 6 s, duration 8 (explicit `timestamp`s, the middle key early)
    spread       the same keys without `timestamp`: spread evenly over the duration (0, 4, 8)
    two paths    two paths of two keys each (5 s and 3 s): the second follows the first, then the first again
    fade         the `timestamps` path with `camerafade`
"""
import json
import os
import subprocess
import sys

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
KEYS = [("0 200 1200", "0 0 0"), ("500 100 700", "0 0 0"), ("-400 300 1000", "0 50 0")]
SPEC = [("0 0 -400", "0 0 0", "1 1 1", 1200), ("-500 0 0", "0 30 0", "1 1 1", 600), ("500 0 0", "0 -30 10", "1 1 1", 600),
        ("0 300 200", "40 0 0", "1 1 1", 500), ("-300 -250 300", "0 0 25", "1 1 1", 400), ("350 -250 100", "20 20 20", "1.3 0.8 1", 400)]


def transform(i, stamp=None):
    eye, center = KEYS[i]
    entry = {"eye": eye, "center": center, "up": "0 1 0", "zoom": 1.0}
    if stamp is not None:
        entry["timestamp"] = stamp
    return entry


def paths(case):
    if case in ('timestamps', 'fade'):
        return [{"name": "a", "duration": 8.0, "transforms": [transform(0, 0.0), transform(1, 1.0), transform(2, 6.0)]}]
    if case == 'spread':
        return [{"name": "a", "duration": 8.0, "transforms": [transform(0), transform(1), transform(2)]}]
    if case == 'two paths':
        return [{"name": "a", "duration": 5.0, "transforms": [transform(0, 0.0), transform(1, 5.0)]},
                {"name": "b", "duration": 3.0, "transforms": [transform(2, 0.0), transform(0, 3.0)]}]
    raise SystemExit('unknown case ' + case)


def make(out, case):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "camera path " + case, "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    os.makedirs(out + '/cameras', exist_ok=True)
    json.dump({"paths": paths(case)}, open(out + '/cameras/path.json', 'w'), indent=1)
    objects = []
    for i, (origin, angles, scale, size) in enumerate(SPEC):
        objects.append({"id": 10 + i, "name": "p%d" % i, "image": "models/centurion 1080p.json", "origin": origin, "angles": angles,
                        "scale": scale, "size": "%d %d" % (size, size * 9 // 16), "alpha": 1.0, "color": "1 1 1", "visible": True})
    general = {"orthogonalprojection": None, "fov": 50.0, "nearz": 1.0, "farz": 10000.0, "clearcolor": "0.1 0.1 0.3", "bloom": False,
               "cameraparallax": False, "camerafade": case == 'fade'}
    json.dump({"version": 3, "camera": {"center": "0 0 0", "eye": "0 200 1200", "up": "0 1 0", "paths": ["cameras/path.json"]}, "general": general,
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if sys.argv[1:2] == ['list']:
        print('timestamps spread "two paths" fade')
    elif len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

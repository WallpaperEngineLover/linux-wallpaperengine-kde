#!/usr/bin/env python3
"""WE 2.9 paths: layers following curved path objects (automatic, mirrored, free and corner handles, open and closed,
progress past the end, aligned and not), for live WE 2.9 (WE_INSTALL=we29) and this engine; `read` prints each
follower tile's centre and size, found by its own colour.

    path_follow.py make <outdir>
    path_follow.py read <we frame> <ours png>

The last four hang below a path: without a source and with `pathsource` 0 they follow the parent, with a source of their own that path,
and with `pathfollow` off they stay at their origin.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
PATHS = [
    (70, False, [("200 150 0", 0, None, None), ("600 450 0", 0, None, None), ("1000 200 0", 0, None, None), ("1300 500 0", 0, None, None)]),
    (71, True, [("1450 200 0", 0, None, None), ("1800 300 0", 0, None, None), ("1700 700 0", 0, None, None), ("1400 600 0", 0, None, None)]),
    (72, False, [("200 650 0", 1, None, "200 250 0"), ("700 900 0", 2, "-100 -200 0", "300 0 0"), ("1100 650 0", 3, None, None)]),
]
FOLLOWERS = [
    (70, 0.0, False), (70, 0.2, True), (70, 0.45, False), (70, 0.7, True), (70, 1.0, False),
    (71, 0.1, True), (71, 0.4, False), (71, 0.85, True), (71, 1.3, False),
    (72, 0.15, True), (72, 0.5, False), (72, 0.8, True),
]
CHILDREN = [
    {"parent": 70, "pathfollow": True, "pathprogress": 0.33},
    {"parent": 70, "pathfollow": True, "pathprogress": 0.57, "pathsource": 0},
    {"parent": 70, "pathfollow": True, "pathprogress": 0.6, "pathsource": 71},
    {"parent": 70, "pathfollow": False, "pathprogress": 0.6, "pathsource": 0, "origin": "960 950 0"},
]


def color(index):
    hue = index * 0.618 % 1.0
    rgb = np.array([abs(hue * 6 - 3) - 1, 2 - abs(hue * 6 - 2), 2 - abs(hue * 6 - 4)]).clip(0, 1)
    return rgb * 0.9 + 0.05


def make(out):
    os.system('%s %s/material_blending.py make %s --no-tiles' % (sys.executable, HERE, out))
    scene = json.load(open(out + '/scene.json'))
    objects = scene['objects'][:1]
    json.dump({"autosize": False, "material": "materials/tile_normal.json"}, open(out + '/models/tile.json', 'w'))
    for pid, closed, points in PATHS:
        pts = []
        for position, mode, incoming, outgoing in points:
            p = {"position": position, "mode": mode}
            if incoming:
                p["incoming"] = incoming
            if outgoing:
                p["outgoing"] = outgoing
            pts.append(p)
        objects.append({"id": pid, "name": "path%d" % pid, "origin": "0 0 0", "visible": True, "path": {"closed": closed, "points": pts}})
    for index, (pid, progress, align) in enumerate(FOLLOWERS):
        objects.append({"id": 100 + index, "name": "f%d" % index, "image": "models/tile.json", "origin": "0 0 0", "size": "40 16",
                        "color": "%g %g %g" % tuple(color(index)), "pathsource": pid, "pathfollow": True, "pathprogress": progress,
                        "pathalign": align, "visible": True})
    for index, fields in enumerate(CHILDREN, len(FOLLOWERS)):
        objects.append({"id": 100 + index, "name": "f%d" % index, "image": "models/tile.json", "origin": "0 0 0", "size": "40 16",
                        "color": "%g %g %g" % tuple(color(index)), "pathalign": False, "visible": True, **fields})
    scene['objects'] = objects
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)
    project = json.load(open(out + '/project.json'))
    project['title'] = 'path follow'
    json.dump(project, open(out + '/project.json', 'w'))


def find(image):
    a = np.asarray(image).astype(float) / 255
    rows = []
    for index in range(len(FOLLOWERS) + len(CHILDREN)):
        mask = np.abs(a - color(index)).max(axis=2) < 0.03
        ys, xs = np.nonzero(mask)
        rows.append(None if len(xs) < 20 else (xs.mean(), ys.mean(), xs.max() - xs.min() + 1, ys.max() - ys.min() + 1))
    return rows


def read(we_path, ours_path):
    we = find(Image.open(we_path).convert('RGB').crop((4, 30, 1924, 1088)))
    ours = find(Image.open(ours_path).convert('RGB').resize((1920, 1058)))
    for index, (w, o) in enumerate(zip(we, ours)):
        fmt = lambda r: 'missing' if r is None else '%7.1f %7.1f %4d x %-4d' % r
        delta = '' if w is None or o is None else 'd %.1f' % np.hypot(w[0] - o[0], w[1] - o[1])
        print('f%-2d %s | %s %s' % (index, fmt(w), fmt(o), delta))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)

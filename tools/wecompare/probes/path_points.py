#!/usr/bin/env python3
"""Animated points of a path object (WE 2.9: every point value is a property "point<id>position" ... of the object).

    path_points.py make <outdir> [paused frame]    writes the scene; with a frame the timelines stand there (startpaused
                                                   needs a script, so a one key animation holds the values of that frame)
    path_points.py read <picture>                  where the squares are, as fractions of the picture

Red follows a path whose second point moves (local timeline), green one whose mirrored handle does, blue one whose free
incoming handle is a child of the point's timeline, yellow one whose point has a script, cyan one
animated as a whole like the 2.9.74 editor does it (keys relative to the value, all points on the clock of the first).
"""
import json
import os
import sys

W, H = 1920, 1080
COLORS = {'red': (1, 0, 0), 'green': (0, 1, 0), 'blue': (0, 0, 1), 'yellow': (1, 1, 0), 'cyan': (0, 1, 1)}


def key(frame, value):
    none = {"enabled": False, "x": 0, "y": 0}
    return {"frame": frame, "value": value, "back": none, "front": none, "lockangle": True, "locklength": True}


def animated(start, end, frame, **options):
    channels = {}
    for index, (a, b) in enumerate(zip(start, end)):
        if frame is None:
            channels['c%d' % index] = [key(0, a), key(60, b)]
        else:
            channels['c%d' % index] = [key(0, a + (b - a) * frame / 60)]
    return {"animation": dict(channels, options=dict({"fps": 30, "length": 60, "mode": "mirror"}, **options)), "value": '%g %g %g' % tuple(start)}


def whole(value, move, frame, **options):
    made = animated((0, 0, 0), move, frame, **options)
    made["animation"].update(relative=True, scope="local")
    made["value"] = value
    return made


def make(out, frame=None):
    for sub in ('materials', 'models'):
        os.makedirs(out + '/' + sub, exist_ok=True)
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericimage4", "textures": ["util/white"]}]}, open(out + '/materials/square.json', 'w'))
    json.dump({"autosize": False, "material": "materials/square.json"}, open(out + '/models/square.json', 'w'))

    def point(number, position, **members):
        return dict({"id": number, "position": position, "incoming": "0 0 0", "outgoing": "0 0 0", "mode": 3}, **members)

    paths = {
        'red': [point(1, "200 800 0"), point(2, animated((900, 800, 0), (900, 400, 0), frame))],
        'green': [point(1, "200 600 0", mode=1, outgoing=animated((0, 0, 0), (300, 400, 0), frame)), point(2, "900 600 0")],
        'blue': [point(1, "1000 800 0"),
                 point(2, animated((1700, 800, 0), (1700, 700, 0), frame, children=[{"key": "point2incoming"}]), mode=2,
                       incoming=animated((0, 0, 0), (-300, -400, 0), frame, parent={"key": "point2position"}))],
        'yellow': [point(1, "1000 500 0"),
                   point(2, {"script": "'use strict';\nexport function update(value) {\n\tvalue.y = 200;\n\treturn value;\n}\n",
                             "value": "1700 500 0"})],
        'cyan': [point(1, whole("1000 200 0", (0, -150, 0), frame, pathanimation=True, children=[{"key": "point2position"}])),
                 point(2, whole("1700 200 0", (100, 90, 0), frame, parent={"key": "point1position"}))],
    }
    objects = []
    for index, (name, points) in enumerate(paths.items()):
        objects.append({"id": 10 + index, "name": name + " path", "origin": "0 0 0", "angles": "0 0 0", "scale": "1 1 1", "visible": True,
                        "path": {"closed": False, "points": points}})
        objects.append({"id": 20 + index, "name": name, "image": "models/square.json", "size": "60 60", "origin": "0 0 0", "angles": "0 0 0",
                        "scale": "1 1 1", "visible": True, "color": ' '.join(map(str, COLORS[name])), "pathfollow": True,
                        "pathsource": 10 + index, "pathprogress": 0.5, "pathalign": False})
    json.dump({"camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"ambientcolor": "1 1 1", "skylightcolor": "1 1 1", "clearcolor": "0 0 0", "clearenabled": True, "bloom": False,
                           "orthogonalprojection": {"width": W, "height": H}, "nearz": 0.01, "farz": 10000, "fov": 50, "zoom": 1},
               "objects": objects, "version": 0}, open(out + '/scene.json', 'w'), indent=1)
    json.dump({"file": "scene.json", "title": "path points", "type": "scene"}, open(out + '/project.json', 'w'))


def read(picture):
    import numpy as np
    from PIL import Image
    pixels = np.asarray(Image.open(picture).convert('RGB'), np.int32)
    for name, color in COLORS.items():
        ys, xs = np.nonzero(np.all([pixels[..., c] > 150 if color[c] else pixels[..., c] < 60 for c in range(3)], axis=0))
        print(name, 'gone' if not len(xs) else '%.4f %.4f' % (xs.mean() / pixels.shape[1], ys.mean() / pixels.shape[0]))


if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] not in ('make', 'read'):
        sys.exit(__doc__)
    if sys.argv[1] == 'make':
        make(sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else None)
    else:
        read(sys.argv[2])

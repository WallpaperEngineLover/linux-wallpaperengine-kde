#!/usr/bin/env python3
"""What a script's string does to a vector property, in live Wallpaper Engine and in this engine.

    vector_string.py make <outroot> scale|color|origin|size   one scene per case: <outroot>/vs_<kind>_<NN>
    vector_string.py read <refs dir> scale|color|origin|size [--we]   prints what every case shows
    (--we: the frames are grabs of the live WE screen, crop its window; otherwise they are headless renders)

Each scene has one block, a solid layer whose vector property has an update() that returns the case's string (or a
raw JS expression for the cases starting with `=`, which are controls: a real Vec3, a Vec3 plus a number). `scale`
(Vec3, 1 1 1) and `size` (Vec2, 120 120) are read as the block's measured width and height in layer units, `origin`
(Vec3, 960 540 0) as its centre, `color` (Vec3, 0.2 0.4 0.6) as its colour. A scene is one block so that a string
that makes the block huge or sends it away can't hide the others. `none` is the unscripted block, it also calibrates the
scale of the grab.
"""
import json, os, sys
import numpy as np
from PIL import Image

NUMBERS = {'scale': ('2', '3', '1.5', '4'), 'color': ('1', '0.5', '0.25', '0.9'),
           'origin': ('1300', '300', '0', '7'), 'size': ('300', '200', '1', '7')}
BASE = {'scale': "1 1 1", 'color': "0.2 0.4 0.6", 'origin': "960 540 0", 'size': "120 120"}
TEMPLATES = ["{a} {b} {c}", "{a}", "{a} {b}", "", "abc", "{a},{b},{c}", "{a}, {b}", "0x10 {b} {c}", "nan {b} {c}",
             "inf {b} {c}", "Infinity {b} {c}", "{a} x {c}", "  {a}  {b} ", "{a} {b} {c} {d}", "{a}px {b}px", "{a};{b}",
             "{a}\t{b}", "1e1 {b}", ".5 {b}", "-{a} {b}"]
CONTROLS = ["=new Vec3({a},{b},{c})", "=new Vec2({a},{b})", "=value + 1", "=String(value)", "=value.x",
            "={{x:{a},y:{b},z:{c}}}", "={{x:{a},y:{b}}}", "=[{a},{b},{c}]", "={a}"]


def cases(kind):
    a, b, c, d = NUMBERS[kind]
    out = [("none", None)]
    out += [(repr(t.format(a=a, b=b, c=c, d=d)), t.format(a=a, b=b, c=c, d=d)) for t in TEMPLATES]
    out += [(t.format(a=a, b=b, c=c, d=d), t.format(a=a, b=b, c=c, d=d)) for t in CONTROLS]
    return out


def scripted(value, text):
    if text is None:
        return value
    result = text[1:] if text.startswith('=') else json.dumps(text)
    return {"script": "'use strict';\nexport function update(value) {\n  return %s;\n}\n" % result,
            "scriptproperties": {}, "value": value}


def make(root, kind):
    for i, (_, text) in enumerate(cases(kind)):
        out = '%s/vs_%s_%02d' % (root, kind, i)
        os.makedirs(out, exist_ok=True)
        json.dump({"file": "scene.json", "type": "scene", "title": "vector string " + kind, "general": {"properties": {}}},
                  open(out + '/project.json', 'w'))
        block = {"id": 10, "name": "block", "image": "models/util/solidlayer.json", "origin": "960 540 0",
                 "size": "120 120", "color": "1 1 1", "alpha": 1.0, "scale": "1 1 1", "visible": True}
        if kind == 'origin':
            block.update({"size": "100 100", "color": "1 1 1"})
        if kind == 'color':
            block.update({"size": "400 400", "color": "0.2 0.4 0.6"})
        block[kind] = scripted(BASE[kind], text)
        objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                    "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True}, block]
        json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                   "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                               "bloom": False, "cameraparallax": False},
                   "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def last_frame(directory):
    if os.path.isfile(directory + '.png'):
        return directory + '.png'
    if not os.path.isdir(directory):
        return None
    frames = sorted(f for f in os.listdir(directory) if f.endswith('.png') and f.startswith('f'))
    if not frames:
        frames = sorted(f for f in os.listdir(directory) if f.endswith('.png'))
    return directory + '/' + frames[-1] if frames else None


def measure(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    mask = pixels.sum(axis=2) > 40
    if not mask.any():
        return None
    ys, xs = np.nonzero(mask)
    height, width = mask.shape
    touches = xs.min() == 0 or ys.min() == 0 or xs.max() == width - 1 or ys.max() == height - 1
    centre = pixels[(ys.min() + ys.max()) // 2, (xs.min() + xs.max()) // 2] / 255
    return dict(x0=xs.min(), x1=xs.max() + 1, y0=ys.min(), y1=ys.max() + 1, rgb=centre, touches=touches,
                width=width, height=height)


def read(refs, kind, we):
    results = []
    for i, (label, _) in enumerate(cases(kind)):
        directory = '%s/vs_%s_%02d' % (refs, kind, i)
        path = last_frame(directory)
        results.append((label, measure(path, we) if path else 'missing'))
    base = results[0][1]
    if not isinstance(base, dict):
        sys.exit('the unscripted case did not render')
    for label, m in results:
        if m == 'missing':
            print('%-28s missing' % label)
        elif m is None:
            print('%-28s gone' % label)
        elif kind == 'color':
            print('%-28s rgb %.3f %.3f %.3f' % (label, *m['rgb']))
        else:
            # layer units from the none block: its own size is known (120 or 100 for origin, 120 for size)
            known = 100.0 if kind == 'origin' else 120.0
            kx = (base['x1'] - base['x0']) / known
            ky = (base['y1'] - base['y0']) / known
            w, h = (m['x1'] - m['x0']) / kx, (m['y1'] - m['y0']) / ky
            cx = ((m['x0'] + m['x1']) / 2 - (base['x0'] + base['x1']) / 2) / kx + 960
            cy = 540 - ((m['y0'] + m['y1']) / 2 - (base['y0'] + base['y1']) / 2) / ky
            note = '  (touches the window edge)' if m['touches'] else ''
            if kind == 'origin':
                print('%-28s centre %7.1f %7.1f%s' % (label, cx, cy, note))
            else:
                print('%-28s width %7.1f height %7.1f%s' % (label, w, h, note))


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'make' and sys.argv[3] in NUMBERS:
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read' and sys.argv[3] in NUMBERS:
        read(sys.argv[2], sys.argv[3], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

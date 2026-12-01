#!/usr/bin/env python3
"""Does a script's exported `cursorHitTest` decide whether a layer receives cursor events, in live Wallpaper Engine and in this
engine? (scenescript64 export 7; the other cursor exports are 8-13.)

    cursor_hittest.py make <outdir>              writes the scene
    cursor_hittest.py clicks we|ours             prints the pointer plan: WE's `we_cursor.sh` argument, or ours' LWE_HEADLESS_CURSOR_PATH
    cursor_hittest.py read <png> [--we]          prints each layer's click count

Three solid layers (200x200 at scene x 300, 600, 900, y 540) whose `visible` script counts its cursorClick calls in
shared.cN, and three reader blocks (top row) whose colour is the count (red = count / 4):
  L1 only cursorClick
  L2 cursorHitTest returns true, and cursorClick
  L3 cursorHitTest returns false, and cursorClick
Clicks: inside L1, far from every layer, inside L3. With the hit test deciding, L1 counts 1, L2 counts 3 and L3 counts 0.
"""
import json, os, sys
import numpy as np
from PIL import Image

LAYERS = [(300, 540), (600, 540), (900, 540)]
CLICKS = [(300, 540), (1500, 200), (900, 540)]
HIT = [None, 'true', 'false']


def script(index, hit):
    test = "export function cursorHitTest(event) {\n  return %s;\n}\n" % hit if hit else ''
    return ("'use strict';\n%sexport function cursorClick(event) {\n  shared.c%d = (shared.c%d || 0) + 1;\n}\n"
            "export function update(value) {\n  return value;\n}\n") % (test, index, index)


def reader(index):
    return ("'use strict';\nexport function update(value) {\n  const c = shared.c%d || 0;\n"
            "  return new Vec3(Math.min(1, c / 4), 0.25, 0.25);\n}\n") % index


def make(out):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "cursor hit test", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    solid = "models/util/solidlayer.json"
    objects = [{"id": 1, "name": "bg", "image": solid, "size": "1920 1080", "origin": "960 540 0", "color": "0 0 0",
                "alpha": 1.0, "visible": True}]
    for i, ((x, y), hit) in enumerate(zip(LAYERS, HIT)):
        objects.append({"id": 10 + i, "name": "L%d" % (i + 1), "image": solid, "size": "200 200", "origin": "%d %d 0" % (x, y),
                        "color": "0.5 0.5 0.5", "alpha": 1.0,
                        "visible": {"script": script(i + 1, hit), "scriptproperties": {}, "value": True}})
        objects.append({"id": 20 + i, "name": "R%d" % (i + 1), "image": solid, "size": "150 150",
                        "origin": "%d 900 0" % (300 + 300 * i), "alpha": 1.0, "visible": True,
                        "color": {"script": reader(i + 1), "scriptproperties": {}, "value": "0 0 0"}})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


def plan(kind):
    if kind == 'we':
        return ' '.join('%d,%d,c' % (4 + x * 1916 / 1920, 30 + (1080 - y) * 1050 / 1080) for x, y in CLICKS)
    parts = []
    for n, (x, y) in enumerate(CLICKS):
        t = 1.0 + n
        parts.append('%.1f:%.5f,%.5f,d;%.1f:%.5f,%.5f' % (t, x / 1920, 1 - y / 1080, t + 0.3, x / 1920, 1 - y / 1080))
    return ';'.join(parts)


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    kx, ky = width / 1920.0, height / 1080.0
    for i in range(3):
        r, g, b = pixels[int((1080 - 900) * ky), int((300 + 300 * i) * kx)] / 255
        print('L%d clicks %.1f' % (i + 1, r * 4))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'clicks':
        print(plan(sys.argv[2]))
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
"""Is a script's exported `applyGeneralSettings(settings)` called, and with what, in live Wallpaper Engine and in this engine
(scenescript64 export 5)?

    general_settings.py make <outdir>
    general_settings.py read <png> [--we]

A `visible` script exports applyGeneralSettings and stores what it gets in shared.gs, a reader block shows it:
the position of each handler's first call in the call sequence (1 = first) is shown as position / 5: block one red init,
green applyUserProperties, blue applyGeneralSettings, block two red update.
"""
import json, os, sys
import numpy as np
from PIL import Image

SCRIPT = """'use strict';
function note(code) {
  shared.pos = shared.pos || {};
  shared.n = shared.n || 0;
  if (!shared.pos[code]) shared.pos[code] = ++shared.n;
}
export function init(value) { note('i'); }
export function applyUserProperties(properties) { note('p'); }
export function applyGeneralSettings(settings) {
  note('g');
  shared.gs = settings;
  shared.keys = Object.keys(settings || {});
}
export function update(value) {
  note('u');
  return value;
}
"""
READER = """'use strict';
export function update(value) {
  const p = shared.pos || {};
  return new Vec3((p[%s] || 0) / 5, (p[%s] || 0) / 5, (p[%s] || 0) / 5);
}
"""


def make(out):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "general settings", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    solid = "models/util/solidlayer.json"
    objects = [{"id": 1, "name": "bg", "image": solid, "size": "1920 1080", "origin": "960 540 0", "color": "0 0 0",
                "alpha": 1.0, "visible": True},
               {"id": 10, "name": "host", "image": solid, "size": "100 100", "origin": "300 540 0", "color": "0.5 0.5 0.5",
                "alpha": 1.0, "visible": {"script": SCRIPT, "scriptproperties": {}, "value": True}},
               {"id": 20, "name": "reader", "image": solid, "size": "300 300", "origin": "700 540 0", "alpha": 1.0,
                "visible": True, "color": {"script": READER % ("'i'", "'p'", "'g'"), "scriptproperties": {}, "value": "0 0 0"}},
               {"id": 21, "name": "reader2", "image": solid, "size": "300 300", "origin": "1100 540 0", "alpha": 1.0,
                "visible": True, "color": {"script": READER % ("'u'", "'x'", "'x'"), "scriptproperties": {}, "value": "0 0 0"}}]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": True, "bloomstrength": 2.0, "bloomthreshold": 0.5, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    first = pixels[int(540 * height / 1080), int(700 * width / 1920)] / 255
    second = pixels[int(540 * height / 1080), int(1100 * width / 1920)] / 255
    positions = {'init': first[0], 'applyUserProperties': first[1], 'applyGeneralSettings': first[2], 'update': second[0]}
    seen = {k: round(float(v) * 5) for k, v in positions.items() if round(float(v) * 5) > 0}
    print('position of the first call:', ', '.join('%s %d' % kv for kv in sorted(seen.items(), key=lambda kv: kv[1])) or 'none')


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

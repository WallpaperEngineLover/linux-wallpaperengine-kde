#!/usr/bin/env python3
"""What a script's update() result does to a float, bool or string property, in live Wallpaper Engine and in this engine.
(vector_string.py is the same for vectors.)

    script_returns.py make <outroot> float|visible_t|visible_f|string   one scene per case: <outroot>/sr_<kind>_<NN>
    script_returns.py read <refs dir> float|visible_t|visible_f|string [--we]

Each scene has one block (a white solid layer) and the property under test:
  float      the block's `alpha` (0.5 as default): read as the block's grey level
  visible_t  the block's `visible` (true as default): read as shown or not
  visible_f  the same with false as default
  string     a text layer's `text` ("AAAAAAA" as default); a second block's colour script reads it back through
             thisScene.getLayer ('txt').text: red = length / 20, green = it is a JS string
Cases are JS expressions the update() returns; `none` is the unscripted scene.
"""
import json, os, shutil, sys
import numpy as np
from PIL import Image

CASES = {
    'float': ['0.9', "'0.9'", 'true', 'null', 'undefined', '[0.9]', '({ x: 0.9 })', "''", 'NaN', '({ valueOf: () => 0.9 })'],
    'visible_t': ['false', '0', '1', "'false'", "''", "'x'", 'null', 'undefined', '[]', '({})', 'NaN'],
    'visible_f': ['true', '1', "'true'", "'x'", '[1]', '({})', 'null', 'undefined'],
    'string': ["'str12'", '5', 'true', 'false', '0', 'null', 'undefined', '({})', '[1, 2]', 'NaN', "''"],
}
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def cases(kind):
    return [('none', None)] + [(c, c) for c in CASES[kind]]


def scripted(value, expression):
    if expression is None:
        return value
    return {"script": "'use strict';\nexport function update(value) {\n  return %s;\n}\n" % expression,
            "scriptproperties": {}, "value": value}


READER = """'use strict';
export function update(value) {
  const t = thisScene.getLayer('txt').text;
  return new Vec3(Math.min(1, String(t).length / 20), typeof t === 'string' ? 1 : 0, 0.5);
}
"""


def make(root, kind):
    for i, (_, expression) in enumerate(cases(kind)):
        out = '%s/sr_%s_%02d' % (root, kind, i)
        os.makedirs(out + '/fonts', exist_ok=True)
        shutil.copy(ASSETS + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
        json.dump({"file": "scene.json", "type": "scene", "title": "script returns " + kind, "general": {"properties": {}}},
                  open(out + '/project.json', 'w'))
        objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                    "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True}]
        block = {"id": 10, "name": "block", "image": "models/util/solidlayer.json", "size": "400 400",
                 "origin": "960 540 0", "color": "1 1 1", "alpha": 1.0, "visible": True}
        if kind == 'float':
            block['alpha'] = scripted(0.5, expression)
        elif kind == 'visible_t':
            block['visible'] = scripted(True, expression)
        elif kind == 'visible_f':
            block['visible'] = scripted(False, expression)
        else:
            block['color'] = {"script": READER, "scriptproperties": {}, "value": "0 0 0"}
            objects.append({"id": 11, "name": "txt", "origin": "300 900 0", "scale": "1 1 1", "angles": "0 0 0",
                            "visible": True, "font": "fonts/mono.ttf", "pointsize": 40.0, "size": "600 100",
                            "text": scripted("AAAAAAA", expression)})
        # a marker that is always there: a hidden block would leave a flat black frame, which render_we.py takes for a
        # scene that has not drawn yet
        objects.append({"id": 12, "name": "marker", "image": "models/util/solidlayer.json", "size": "60 60",
                        "origin": "100 100 0", "color": "1 1 1", "alpha": 1.0, "visible": True})
        objects.append(block)
        json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                   "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                               "bloom": False, "cameraparallax": False},
                   "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def last_frame(directory):
    if os.path.isfile(directory + '.png'):
        return directory + '.png'
    if not os.path.isdir(directory):
        return None
    frames = sorted(f for f in os.listdir(directory) if f.startswith('f') and f.endswith('.png'))
    return directory + '/' + frames[-1] if frames else None


def read(refs, kind, we):
    for i, (label, _) in enumerate(cases(kind)):
        path = last_frame('%s/sr_%s_%02d' % (refs, kind, i))
        if path is None:
            print('%-26s missing' % label)
            continue
        image = Image.open(path).convert('RGB')
        if we:
            image = image.crop((4, 30, image.width, image.height))
        pixels = np.asarray(image).astype(np.float32) / 255
        h, w = pixels.shape[:2]
        centre = pixels[h // 2 - 15:h // 2 + 15, w // 2 - 15:w // 2 + 15].reshape(-1, 3).mean(axis=0)
        if kind == 'float':
            print('%-26s grey %.3f' % (label, centre.mean()))
        elif kind.startswith('visible'):
            print('%-26s %s' % (label, 'shown' if centre.mean() > 0.5 else 'hidden'))
        else:
            print('%-26s length %4.1f  string %s' % (label, centre[0] * 20, 'yes' if centre[1] > 0.5 else 'no'))


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'make' and sys.argv[3] in CASES:
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read' and sys.argv[3] in CASES:
        read(sys.argv[2], sys.argv[3], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

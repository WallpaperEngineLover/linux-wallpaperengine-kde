#!/usr/bin/env python3
"""Checks that a scene script can read and write the scene's general settings through thisScene, and the sort flags.

    tools/check_scene_script_settings.py <binary> [assets dir]

settings: a scene with two solid layers whose colour scripts write some settings (fog, HDR bloom, gravity, wind,
transparent sorting) and read them back into the layer's colour, rendered with tools/headless_render.sh and compared
with what the scripts must have read.
sorting: two overlapping layers whose array order and `sortorder` disagree, with no flag (array order, the second layer
is on top), with customsortorder (by sortorder, the first layer on top) and with customsortorder plus transparentsorting
(array order again, WE's rule is flags & 0x3000 == 0x2000).
global scope: top level code cannot read engine.frametime, input.cursorLeftDown or call isPortrait or the layer list functions, registerAsset
works only there, update() can read all of them (shown as colours).
layers: a script destroys a layer and in the same update reads getLayerCount and enumerateLayers, both must already
leave the queued layer out, shown as the colour of the probe layer.
Exit code 0 when everything matches. Needs the assets folder of Wallpaper Engine (LWE_ASSETS_DIR or the second
argument) and the headless render's requirements.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))

LEFT = """'use strict';
export function update(value) {
  thisScene.fogdistancestart = 4;
  thisScene.bloomhdriterations = 5;
  return new Vec3(thisScene.fogdistancestart / 10, thisScene.windenabled ? 0.8 : 0.2, thisScene.gravitystrength / 10);
}
"""

RIGHT = """'use strict';
export function update(value) {
  thisScene.transparentsorting = true;
  thisScene.fogheightcolor = new Vec3(0.25, 0.5, 0.75);
  const c = thisScene.fogheightcolor;
  return new Vec3(thisScene.winddirection.x, thisScene.bloomhdriterations / 10, thisScene.transparentsorting ? c.z : 0);
}
"""

EXPECTED = {'left': (0.4, 0.8, 0.25), 'right': (0.6, 0.5, 0.75)}


def make(out, assets):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "scene settings", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True}]
    for ident, name, x, script in ((10, 'left', 600, LEFT), (11, 'right', 1300, RIGHT)):
        objects.append({"id": ident, "name": name, "image": "models/util/solidlayer.json", "size": "400 400",
                        "origin": "%d 540 0" % x, "color": {"script": script, "scriptproperties": {}, "value": "0 0 0"},
                        "alpha": 1.0, "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False, "windenabled": True,
                           "winddirection": "0.6 0.8 0", "gravitystrength": 2.5, "bloomhdriterations": 6,
                           "fogdistancestart": 2.0},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


DESTROY = """'use strict';
let seen = null;
export function update(value) {
  if (seen === null) {
    thisScene.destroyLayer(thisScene.getLayer('victim'));
    seen = new Vec3(thisScene.enumerateLayers().length / 10, thisScene.getLayerCount() / 10, 0.5);
  }
  return seen;
}
"""


# top level code may not read the live values, update may
GLOBAL_A = """'use strict';
let top = [0.2, 0.2, 0.2];
try { engine.frametime; } catch (e) { top[0] = 0.8; }
try { input.cursorLeftDown; } catch (e) { top[1] = 0.8; }
let refused = 0;
for (const call of [() => engine.isPortrait(), () => thisScene.getLayerCount(), () => thisScene.enumerateLayers(),
                    () => thisScene.getLayer('top'), () => thisScene.getLayerIndex(thisLayer)]) {
  try { call(); } catch (e) { ++refused; }
}
if (refused === 5) { top[2] = 0.8; }
export function update(value) {
  return new Vec3(top[0], top[1], top[2]);
}
"""

GLOBAL_B = """'use strict';
let allowed = 0.2;
try { engine.registerAsset('models/util/solidlayer.json'); allowed = 0.8; } catch (e) { }
export function update(value) {
  let refused = 0.2;
  try { engine.registerAsset('models/util/solidlayer.json'); } catch (e) { refused = 0.8; }
  const reads = engine.frametime >= 0 && engine.runtime >= 0 && engine.canvasSize.x > 0 && engine.screenResolution.x > 0
    && typeof engine.isPortrait() === 'boolean' && input.cursorScreenPosition !== undefined;
  return new Vec3(allowed, refused, reads ? 0.8 : 0.2);
}
"""


def make_global(out):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "global scope", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    layer = {"image": "models/util/solidlayer.json", "size": "400 400", "alpha": 1.0, "visible": True}
    objects = [dict(layer, id=1, name="bg", size="1920 1080", origin="960 540 0", color="0 0 0"),
               dict(layer, id=2, name="top", origin="600 540 0",
                    color={"script": GLOBAL_A, "scriptproperties": {}, "value": "0 0 0"}),
               dict(layer, id=3, name="update", origin="1300 540 0",
                    color={"script": GLOBAL_B, "scriptproperties": {}, "value": "0 0 0"})]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def make_destroy(out):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "destroy", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    layer = {"image": "models/util/solidlayer.json", "size": "400 400", "alpha": 1.0, "visible": True}
    objects = [dict(layer, id=1, name="bg", size="1920 1080", origin="960 540 0", color="0 0 0"),
               dict(layer, id=2, name="victim", origin="300 540 0", color="1 0 0"),
               dict(layer, id=3, name="probe", origin="960 540 0",
                    color={"script": DESTROY, "scriptproperties": {}, "value": "0 0 0"})]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


SORT_CASES = (
    ('no flag', {}, (0.0, 1.0, 0.0)),
    ('customsortorder', {"customsortorder": True}, (1.0, 0.0, 0.0)),
    ('customsortorder and transparentsorting', {"customsortorder": True, "transparentsorting": True}, (0.0, 1.0, 0.0)),
)


def make_sorting(out, general):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "sort order", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    layers = [{"id": 10, "name": "red", "image": "models/util/solidlayer.json", "size": "600 600", "origin": "900 540 0",
               "color": "1 0 0", "alpha": 1.0, "visible": True, "sortorder": 2},
              {"id": 11, "name": "green", "image": "models/util/solidlayer.json", "size": "600 600",
               "origin": "1020 540 0", "color": "0 1 0", "alpha": 1.0, "visible": True, "sortorder": 1}]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": dict({"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                                "bloom": False, "cameraparallax": False}, **general),
               "objects": layers}, open(out + '/scene.json', 'w'), indent=1)


def render(binary, assets, scene, shot):
    subprocess.run([os.path.join(HERE, 'headless_render.sh'), binary, shot, '--assets-dir', assets, '--fps', '25',
                    scene], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   env=dict(os.environ, HEADLESS_RENDER_SIZE='1920x1080'))
    return np.asarray(Image.open(shot).convert('RGB')).astype(np.float32) / 255


def sample(pixels, x):
    height, width = pixels.shape[:2]
    cx, cy = int(x / 1920 * width), height // 2
    return pixels[cy - 10:cy + 10, cx - 10:cx + 10].reshape(-1, 3).mean(axis=0)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    binary = os.path.abspath(sys.argv[1])
    assets = sys.argv[2] if len(sys.argv) > 2 else os.environ.get('LWE_ASSETS_DIR', '')
    if not assets:
        sys.exit('no assets folder: pass it or set LWE_ASSETS_DIR')

    work = tempfile.mkdtemp(prefix='scene-settings-')
    failed = False

    make(work + '/scene', assets)
    pixels = render(binary, assets, work + '/scene', work + '/out.png')
    for name, x in (('left', 600), ('right', 1300)):
        colour = sample(pixels, x)
        ok = np.allclose(colour, EXPECTED[name], atol=0.03)
        failed |= not ok
        print('%-5s got %s expected %s %s' % (name, np.round(colour, 3), EXPECTED[name], 'ok' if ok else 'MISMATCH'))

    for index, (label, general, expected) in enumerate(SORT_CASES):
        make_sorting('%s/sort%d' % (work, index), general)
        pixels = render(binary, assets, '%s/sort%d' % (work, index), '%s/sort%d.png' % (work, index))
        colour = sample(pixels, 960)
        ok = np.allclose(colour, expected, atol=0.03)
        failed |= not ok
        print('%-40s overlap %s expected %s %s' % (label, np.round(colour, 3), expected, 'ok' if ok else 'MISMATCH'))

    make_destroy(work + '/destroy')
    pixels = render(binary, assets, work + '/destroy', work + '/destroy.png')
    colour = sample(pixels, 960)
    expected = (0.2, 0.2, 0.5)
    ok = np.allclose(colour, expected, atol=0.03)
    failed |= not ok
    print('%-40s probe %s expected %s %s' % ('layers after destroyLayer', np.round(colour, 3), expected,
                                              'ok' if ok else 'MISMATCH'))

    make_global(work + '/global')
    pixels = render(binary, assets, work + '/global', work + '/global.png')
    for name, x in (('global scope reads refused', 600), ('registerAsset and update reads', 1300)):
        colour = sample(pixels, x)
        ok = np.allclose(colour, (0.8, 0.8, 0.8), atol=0.03)
        failed |= not ok
        print('%-40s got %s expected (0.8, 0.8, 0.8) %s' % (name, np.round(colour, 3), 'ok' if ok else 'MISMATCH'))

    if failed:
        print('kept', work)
    else:
        shutil.rmtree(work, ignore_errors=True)
    print('scene settings and sorting: %s' % ('FAIL' if failed else 'PASS'))
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()

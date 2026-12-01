#!/usr/bin/env python3
"""One puppet object of a library scene (image object with its animation layers, without effects and parent) alone in a small
scene, every animation layer held on one frame (`setFrame (N); rate = 0`), in live WE and in this engine: bone skinning of
many layers, additive layers, morph tracks, draw order and vertex alpha of that item.

    puppet_item.py make <outdir> <item id> <object id> [frame] [scale] [file filter ...]
"""
import json
import os
import subprocess
import sys

ROOT = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960')
SCRIPT = """'use strict';
let n = 0;
export function update(value) {
  if (++n === 4) {
    const c = thisLayer.getAnimationLayerCount();
    for (let i = 0; i < c; i++) { const a = thisLayer.getAnimationLayer(i); if (a) { a.setFrame(%d); a.rate = 0; a.visible = true; } }
  }
  return value;
}
"""


def make(out, item, object_id, frame, scale, filters):
    here = os.path.dirname(os.path.abspath(__file__))
    pkg = '%s/%s/scene.pkg' % (ROOT, item)
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', pkg, out, 'scene.json'], check=True, stdout=subprocess.DEVNULL)
    scene = json.load(open(out + '/scene.json'))
    obj = next(o for o in scene['objects'] if o['id'] == object_id)
    model = obj['image']
    names = filters or [os.path.splitext(os.path.basename(model))[0]]
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', pkg, out] + names, check=True, stdout=subprocess.DEVNULL)
    for key in ('effects', 'parent', 'dependencies'):
        obj.pop(key, None)
    obj.update({"origin": "960 540 0", "scale": "%g %g %g" % (scale, scale, scale), "alpha": {"value": 1.0, "script": SCRIPT % frame, "scriptproperties": {}},
                "visible": True})
    for layer in obj.get('animationlayers', []):
        layer['visible'] = True
        layer['rate'] = 1.0
    scene['objects'] = [obj]
    scene['general']['orthogonalprojection'] = {"width": 1920, "height": 1080}
    scene['general'].update({"clearcolor": "0.1 0.1 0.3", "bloom": False, "cameraparallax": False, "camerashake": False})
    scene.pop('camera', None)
    scene['camera'] = {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"}
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)
    json.dump({"file": "scene.json", "type": "scene", "title": "puppet item", "general": {"properties": {}}}, open(out + '/project.json', 'w'))


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 5 and a[1] == 'make':
        make(a[2], a[3], int(a[4]), int(a[5]) if len(a) > 5 else 100, float(a[6]) if len(a) > 6 else 0.4, a[7:])
    else:
        sys.exit(__doc__)

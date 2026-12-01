#!/usr/bin/env python3
"""A library scene with every animation layer held on one frame (a script object added to the scene calls
`setFrame (N); rate = 0` on each layer that has animation layers), so live WE and this engine can show the same pose of
puppets, morphs, vertex alpha and effects on them. Time driven effects and scripts of the scene still move.

    scene_hold.py make <workshop item id> <outdir> [frame]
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
    for (const l of thisScene.enumerateLayers()) {
      try {
        const c = l.getAnimationLayerCount();
        for (let i = 0; i < c; i++) { const a = l.getAnimationLayer(i); if (a) { a.setFrame(%d); a.rate = 0; } }
      } catch (e) {}
    }
  }
  return value;
}
"""


def make(item, out, frame):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', '%s/%s/scene.pkg' % (ROOT, item), out], check=True, stdout=subprocess.DEVNULL)
    project = {"file": "scene.json", "type": "scene", "title": "hold " + item, "general": {"properties": {}}}
    source = '%s/%s/project.json' % (ROOT, item)
    if os.path.exists(source):
        project = json.load(open(source))
        project['file'] = 'scene.json'
    json.dump(project, open(out + '/project.json', 'w'))
    scene = json.load(open(out + '/scene.json'))
    top = max(o['id'] for o in scene['objects']) + 1
    scene['objects'].append({"id": top, "name": "holder", "origin": "0 0 0", "visible": {"value": True, "script": SCRIPT % frame, "scriptproperties": {}}})
    json.dump(scene, open(out + '/scene.json', 'w'))


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 100)
    else:
        sys.exit(__doc__)

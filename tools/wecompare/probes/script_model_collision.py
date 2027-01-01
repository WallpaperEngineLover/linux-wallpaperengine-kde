#!/usr/bin/env python3
"""WE 2.9 createModelData `retainTriangleData`: does a particle system with a collisionmodelstatic dependency stop on
a model layer a script made (wallpaper64 2.9.23 `sub_140204830` uses the model's triangle store, which a script model
only has with retainTriangleData)?

    script_model_collision.py make <outdir> [--retain] [--move]

A script builds a flat slab (two triangles, both windings) with createModelData, puts it on a layer with the explicit
id 500 (createLayer keeps a numeric "id") and then creates three particle lanes whose dependency names id 500.
`--retain` sets retainTriangleData, `--move` lowers the slab by 0.6 with applyData 0.2 s in, while the particles are still high
(the store follows updates). The frame shows where the particles came to rest: on the slab (y 0, or -0.6 moved) or
fallen through.
"""
import json
import os
import sys

HOST = """
'use strict';
let slab, moved = false;
function quad(y) {
  const a = [-1.5, y, -1], b = [1.5, y, -1], c = [1.5, y, 1], d = [-1.5, y, 1];
  return new Float32Array([...a, ...b, ...c, ...a, ...c, ...d, ...a, ...c, ...b, ...a, ...d, ...c]);
}
export function init() {
  slab = thisScene.createModelData({ vertexBuffer: quad(0), vertexFormat: [IModelData.POSITION],
    material: 'materials/util/flat.json', isVertexBufferDynamic: true%s });
  thisScene.createLayer({ model: slab, id: 500, name: 'slab', origin: '0 0 0', scale: '1 1 1', angles: '0 0 0' });
  for (let lane = 0; lane < 3; ++lane) {
    thisScene.createLayer({ particle: 'particles/lane.json', name: 'lane' + lane, origin: (-0.6 + 0.6 * lane) + ' 2.5 0.2',
      scale: '1 1 1', angles: '0 0 0', dependencies: [{ id: 500, type: 'collisionmodelstatic', index: 0 }] });
  }
}
export function update(value) {
  if (%s && !moved && engine.runtime > 0.2) { moved = true; slab.applyData({ vertexBuffer: quad(-0.6) }); }
  return value;
}
"""

FIX = lambda name, value: {"name": name, "min": value, "max": value}


def make(out, retain, move):
    out = os.path.abspath(out)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    os.makedirs(out + '/particles', exist_ok=True)
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled',
                           'shader': 'genericparticle', 'textures': ['util/white']}]},
              open(out + '/materials/particle/dot.json', 'w'), indent=1)
    system = {'emitter': [{'name': 'boxrandom', 'id': 1, 'rate': 1, 'distancemax': '0 0 0', 'distancemin': '0 0 0',
                           'origin': '0 0 0'}],
              'initializer': [FIX('lifetimerandom', 10000.0), FIX('sizerandom', 0.2), FIX('colorrandom', '255 0 0'),
                              FIX('velocityrandom', '0 -0.5 0')],
              'operator': [{'name': 'movement', 'gravity': '0 -3 0', 'drag': 0},
                           {'name': 'collisionmodelstatic', 'flags': 0, 'bouncefactor': 0.5, 'collisionbehavior': 'stop'}],
              'renderer': [{'name': 'sprite'}], 'material': 'materials/particle/dot.json', 'maxcount': 1, 'flags': 0,
              'starttime': 0}
    json.dump(system, open(out + '/particles/lane.json', 'w'), indent=1)
    script = HOST % (', retainTriangleData: true' if retain else '', 'true' if move else 'false')
    objects = [{'id': 1, 'name': 'probe', 'origin': '0 0 0', 'visible': {'script': script, 'value': True}}]
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'script model collision', 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    json.dump({'version': 3, 'camera': {'center': '0 0.3 0', 'eye': '0 1.2 5', 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': 50.0, 'nearz': 0.01, 'farz': 1000.0,
                           'clearcolor': '0.15 0.15 0.15', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '1 1 1', 'skylightcolor': '1 1 1'},
               'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 3 and a[1] == 'make':
        make(a[2], '--retain' in a, '--move' in a)
    else:
        sys.exit(__doc__)

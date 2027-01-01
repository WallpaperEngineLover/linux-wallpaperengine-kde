#!/usr/bin/env python3
"""WE 2.9 particle collisionmodelstatic: single particles dropped onto the probe cube of sprite_layer.py, one particle
system per lane, each with its own collision settings, so the frame shows where each particle came to rest.

    particle_static_collision.py make <outdir> [--angles "x y z"] [--box-scale "x y z"] [--flags n] [--size s] [--cursor]
                                               [--rest] [--system-scale "x y z"] [--system-angles "x y z"]

Lanes left to right: stop, delete, bounce with bouncefactor 0, stop with collisionprecision coarse, slide, no collision
operator. `--angles` turns the cube (slanted faces for slide / bounce), `--box-scale` scales it (mirrored with a negative
axis), `--flags` sets the collision operators' flags (4: the particle collides as a sphere of half its size), `--size`
the particle size. `--cursor` swaps the lanes for two mirrored ones, both stop with collisionprecision coarse and a
cursor attract (controlpointattract flag 4) pulling them onto the cube: left with collision flags 8 (WE 2.9 tests
particles the cursor moved every frame, ops 51 / 52), right without (tested every 0.5 s, so it sinks in between).
`--system-scale` / `--system-angles` give the particle systems a transform of their own (the collision normal then goes
through its metric), `--rest` has drag instead of gravity: what slides or bounces comes to rest at a place that depends on
the normal and not on the capture time.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sprite_layer  # noqa: E402

FIX = lambda name, value: {"name": name, "min": value, "max": value}
LANES = [
    {'collisionbehavior': 'stop'},
    {'collisionbehavior': 'delete'},
    {'collisionbehavior': 'bounce', 'bouncefactor': 0.0},
    {'collisionbehavior': 'stop', 'collisionprecision': 'coarse'},
    {'collisionbehavior': 'slide'},
    None,
]


CURSOR_LANES = [(-0.3, {'collisionbehavior': 'stop', 'collisionprecision': 'coarse', 'flags': 8}),
                (0.3, {'collisionbehavior': 'stop', 'collisionprecision': 'coarse', 'flags': 0})]


def make(out, angles, box_scale, flags=0, size=0.12, cursor=False, rest=False, scale='1 1 1', turn='0 0 0'):
    out = os.path.abspath(out)
    sprite_layer.compile_assets(out)
    os.makedirs(out + '/materials/models/box', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    os.makedirs(out + '/particles', exist_ok=True)
    json.dump({'passes': [{'blending': 'normal', 'cullmode': 'normal', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                           'shader': 'generic4', 'combos': {'LIGHTING': 0}, 'constantshadervalues': {'color': '0.5 0.5 0.5'},
                           'textures': ['util/white']}]}, open(out + '/materials/models/box/red.json', 'w'), indent=1)
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled',
                           'shader': 'genericparticle', 'textures': ['util/white']}]},
              open(out + '/materials/particle/dot.json', 'w'), indent=1)
    objects = [{'id': 1, 'name': 'box', 'model': 'models/box/box.mdl', 'origin': '0 0 0', 'angles': angles,
                'scale': box_scale, 'visible': True}]
    lanes = CURSOR_LANES if cursor else [(-0.75 + 0.3 * lane, collision) for lane, collision in enumerate(LANES)]
    for lane, (x, collision) in enumerate(lanes):
        operators = [{'name': 'movement', 'gravity': '0 0 0' if rest else '0 -3 0', 'drag': 1 if rest else 0}]
        if cursor:
            operators.append({'name': 'controlpointattract', 'flags': 4, 'scale': 2, 'threshold': 5})
        if collision is not None:
            operators.append(dict({'name': 'collisionmodelstatic', 'flags': flags, 'bouncefactor': 0.5}, **collision))
        system = {'emitter': [{'name': 'boxrandom', 'id': 1, 'rate': 1, 'distancemax': '0 0 0', 'distancemin': '0 0 0',
                               'origin': '0 0 0'}],
                  'initializer': [FIX('lifetimerandom', 10000.0), FIX('sizerandom', size), FIX('colorrandom', '255 255 255'),
                                  FIX('velocityrandom', '0 -3 0' if rest else '0 -0.5 0')],
                  'operator': operators, 'renderer': [{'name': 'sprite'}], 'material': 'materials/particle/dot.json',
                  'maxcount': 1, 'flags': 0, 'starttime': 0}
        json.dump(system, open(out + '/particles/lane%d.json' % lane, 'w'), indent=1)
        objects.append({'id': 10 + lane, 'name': 'lane%d' % lane, 'particle': 'particles/lane%d.json' % lane,
                        'origin': '%g 2.5 0.2' % x, 'scale': scale, 'angles': turn, 'visible': True,
                        'dependencies': [{'id': 1, 'type': 'collisionmodelstatic', 'index': 0}] if collision else []})
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'static collision', 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    json.dump({'version': 3, 'camera': {'center': '0 0.3 0', 'eye': '0 1.2 5', 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': 50.0, 'nearz': 0.01, 'farz': 1000.0,
                           'clearcolor': '0.15 0.15 0.15', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '1 1 1', 'skylightcolor': '1 1 1'},
               'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 3 and a[1] == 'make':
        make(a[2], a[a.index('--angles') + 1] if '--angles' in a else '0 0 0',
             a[a.index('--box-scale') + 1] if '--box-scale' in a else '1 1 1',
             int(a[a.index('--flags') + 1]) if '--flags' in a else 0,
             float(a[a.index('--size') + 1]) if '--size' in a else 0.12, '--cursor' in a, '--rest' in a,
             a[a.index('--system-scale') + 1] if '--system-scale' in a else '1 1 1',
             a[a.index('--system-angles') + 1] if '--system-angles' in a else '0 0 0')
    else:
        sys.exit(__doc__)

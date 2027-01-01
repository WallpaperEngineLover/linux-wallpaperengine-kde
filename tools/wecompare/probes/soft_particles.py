#!/usr/bin/env python3
"""WE 2.9 soft particles: genericparticle with SOFTBLENDING reads _rt_FullDepthBuffer and fades where the particle
nears the scene behind it. One long lived white particle (size 3) cuts through the opaque probe cube of sprite_layer.py.

    soft_particles.py make <outdir> <off|soft|wide|crossoff|cross>

`soft` = SOFTBLENDING with a soft blend distance of 0.5, `wide` = 2.0, `off` = no soft blending; `cross` / `crossoff` put
a size 4 particle at the cube's centre, cutting through its faces (soft distance 0.5 / none).
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sprite_layer  # noqa: E402

FIX = lambda name, value: {"name": name, "min": value, "max": value}


def make(out, case):
    sprite_layer.compile_assets(out)
    os.makedirs(out + '/materials/models/box', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    os.makedirs(out + '/particles', exist_ok=True)
    json.dump({'passes': [{'blending': 'normal', 'cullmode': 'normal', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                           'shader': 'generic4', 'combos': {'LIGHTING': 0}, 'constantshadervalues': {'color': '0.5 0.5 0.5'},
                           'textures': ['util/white']}]}, open(out + '/materials/models/box/red.json', 'w'), indent=1)
    combos = {} if case in ('off', 'crossoff') else {'SOFTBLENDING': 1}
    constants = {} if case in ('off', 'crossoff') else {'ui_editor_properties_soft_blend_distance': 2.0 if case == 'wide' else 0.5}
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'enabled', 'depthwrite': 'disabled',
                           'shader': 'genericparticle', 'combos': combos, 'constantshadervalues': constants,
                           'textures': ['util/white']}]}, open(out + '/materials/particle/soft.json', 'w'), indent=1)
    system = {'emitter': [{'name': 'boxrandom', 'id': 1, 'rate': 50, 'distancemax': '0 0 0', 'distancemin': '0 0 0',
                           'origin': '0 0 0'}],
              'initializer': [FIX('lifetimerandom', 10000.0), FIX('sizerandom', 4.0 if case.startswith('cross') else 3.0), FIX('colorrandom', '255 255 255'),
                              FIX('velocityrandom', '0 0 0')],
              'operator': [], 'renderer': [{'name': 'sprite'}], 'material': 'materials/particle/soft.json',
              'maxcount': 1, 'flags': 0, 'starttime': 0}
    json.dump(system, open(out + '/particles/soft.json', 'w'), indent=1)
    objects = [
        {'id': 1, 'name': 'box', 'model': 'models/box/box.mdl', 'origin': '0 0 0', 'angles': '0 0.5 0',
         'scale': '1 1 1', 'visible': True},
        {'id': 2, 'name': 'soft', 'particle': 'particles/soft.json', 'origin': '0 0 0' if case.startswith('cross') else '0.2 0.2 0.6', 'scale': '1 1 1',
         'angles': '0 0 0', 'visible': True},
    ]
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'soft particles ' + case, 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    json.dump({'version': 3, 'camera': {'center': '0 0 0', 'eye': '1.5 2 6', 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': 50.0, 'nearz': 0.01, 'farz': 1000.0,
                           'clearcolor': '0.15 0.15 0.15', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '1 1 1', 'skylightcolor': '1 1 1'},
               'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    a = sys.argv
    if len(a) == 4 and a[1] == 'make':
        make(a[2], a[3])
    else:
        sys.exit(__doc__)

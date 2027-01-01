#!/usr/bin/env python3
"""WE 2.9 bone boxes of a model as particle colliders (collisionmodel), with appearances.

    model_bone_boxes.py make <outdir> <case>

    shown      three blocks skinned to three bones, all drawn
    hidden     the clip draws no mesh on the right bone: its box stops counting
    unskinned  the blocks as the compiler writes them, without weights: with appearances no box counts

One particle drops onto each block and one into the gap between the left two, all with behaviour stop. A model without
bone boxes would be one capsule around its bounds, which stops all four at the same height or along its curve.
"""
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import osmodel  # noqa: E402

FIX = lambda name, value: {'name': name, 'min': value, 'max': value}
PLACES = (-90, 0, 90)
DROPS = (-90, -45, 0, 90)


def block(half=22):
    verts, indices = [], []
    for z in (-half, half):
        face, order = osmodel.quad(-half, -half, 2 * half, 2 * half, z)
        indices += [len(verts) + i for i in order]
        verts += face
    return verts, indices


def skin(path):
    """gives every vertex of mesh k all its weight on bone k (vertex format 0xf -> 0x180000f)"""
    data = open(path, 'rb').read()
    out, at = b'', 0
    for k in range(3):
        name = b'materials/models/c%d.json\0' % k
        start = data.index(name, at) + len(name) + 4 + 24
        layout, size = struct.unpack_from('<II', data, start)
        assert layout == 0xF and size % 48 == 0
        out += data[at:start] + struct.pack('<II', 0x180000F, size // 48 * 80)
        for vertex in range(start + 8, start + 8 + size, 48):
            out += data[vertex:vertex + 40] + struct.pack('<4I4f', k, 0, 0, 0, 1, 0, 0, 0) + data[vertex + 40:vertex + 48]
        at = start + 8 + size
    grown = bytearray(out + data[at:])
    shift = len(grown) - len(data)
    for tag in (b'MDLS', b'MDAT', b'MDLA', b'MDLE', b'MDMP'):
        section = grown.find(tag)
        if section >= 0:
            following = struct.unpack_from('<I', grown, section + 9)[0]
            struct.pack_into('<I', grown, section + 9, following + shift if following else 0)
    open(path, 'wb').write(grown)


def model(hidden):
    nodes = [osmodel.node('n%d' % k, (x, 0, 0)) for k, x in enumerate(PLACES)]
    meshes = [osmodel.mesh('m%d' % k, block(), k) for k in range(3)]
    clip = osmodel.animation('idle', nodes, 2, 1, lambda f, n: osmodel.trs((PLACES[n], 0, 0)),
                             selections=lambda f, n: -1 if hidden and n == 2 else 0)
    return nodes, meshes, [{'node': k, 'meshes': [k], 'defaultChoice': 0} for k in range(3)], [clip]


def make(out, name):
    osmodel.CASES[name] = lambda: model(name == 'hidden')
    osmodel.make(out, name)
    root = os.path.join(out, name)
    if name != 'unskinned':
        skin(root + '/models/%s.mdl' % name)
    os.makedirs(root + '/materials/particle', exist_ok=True)
    os.makedirs(root + '/particles', exist_ok=True)
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled',
                           'shader': 'genericparticle', 'textures': ['util/white']}]},
              open(root + '/materials/particle/dot.json', 'w'))
    json.dump({'emitter': [{'name': 'boxrandom', 'id': 1, 'rate': 20, 'distancemax': '0 0 0', 'distancemin': '0 0 0', 'origin': '0 0 0'}],
               'initializer': [FIX('lifetimerandom', 10000.0), FIX('sizerandom', 8), FIX('colorrandom', '255 255 255'),
                               FIX('velocityrandom', '0 -30 0')],
               'operator': [{'name': 'movement', 'gravity': '0 0 0', 'drag': 0},
                            {'name': 'collisionmodel', 'collisionbehavior': 'stop', 'flags': 0, 'bouncefactor': 0.5}],
               'renderer': [{'name': 'sprite'}], 'material': 'materials/particle/dot.json', 'maxcount': 1, 'flags': 0, 'starttime': 0},
              open(root + '/particles/drop.json', 'w'))
    scene = json.load(open(root + '/scene.json'))
    for k, x in enumerate(DROPS):
        scene['objects'].append({'id': 10 + k, 'name': 'drop%d' % k, 'particle': 'particles/drop.json', 'origin': '%d 90 0' % x,
                                 'scale': '1 1 1', 'angles': '0 0 0', 'visible': True,
                                 'dependencies': [{'id': 1, 'type': 'collisionmodel', 'index': 0}]})
    json.dump(scene, open(root + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make' and sys.argv[3] in ('shown', 'hidden', 'unskinned'):
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
"""WE 2.9 "OpenSpace" models (`.osmodel`, schema openspace.model.v1, read by resourcecompiler64 `sub_1400F9A00`) through
the real compiler, laid out as test scenes for render_we.py (WE_INSTALL=we29) and render_ours.sh.

    osmodel.py make <outdir> [case...]     one project per case: <outdir>/<case>/
    osmodel.py compile <outdir> [case...]  only the .mdl files (<outdir>/<case>.mdl)
    osmodel.py compare <outdir> [case | randomN ...]  the real compiler vs lwe-editor-tool osmdl, byte for byte
    osmodel.py shadow <outdir> <case> [angles]  the made case as a shadow caster in a lit scene: <outdir>/<case>_shadow/
                                           and <case>_noshadow/ (OSMODEL_LIGHT=lspot|lpoint: <case>_<light>_shadow/)
                                           (render with with_we_config.py general.user.shadows=high and --shadows high)

The format as the compiler takes it (anything else is refused without a message, exit 2):
  {schema, buffers: [one {uri, byteLength}], materials: [{name, albedoTexture?, featureMaterial?}],
   nodes: [1..128 {name, translation[3], rotation[x y z w], scale[3] (> eps), parent (-1 or an earlier node)}],
   meshes: [{name, vertexBuffer: {buffer, byteOffset, byteLength, vertexCount, stride 32 (48 with color0),
             attributes: {position float32x3 @0, normal float32x3 @12, uv0 float32x2 @24, color0 float32x4 @32}},
             indexBuffer: {buffer, byteOffset, byteLength, indexCount, format uint16|uint32},
             submeshes: [{material, firstIndex, indexCount, billboard?}]}],
   meshSets: [{node, meshes: [mesh...], defaultChoice?}],
   animations: [non-empty; {name, id | sourceAnimationIndex, framesPerSecond, frameCount, loop, endpoint?,
                 bounds: {min, max}, rootMotion?, events?,
                 nodeTransforms {encoding frame_major_float32_trs, nodeCount}: 40 bytes (t, q, s) per node per frame,
                 parentSelections {frame_major_int16_parent_node_index}: int16 per node per frame,
                 meshSelections {frame_major_int16_mesh_set_choice}: int16 per node per frame (-1 none)}]}
   animationStateMachines?: [{id, name, defaultTarget, targets: [{id, name, entryState}],
                               states: [{id, name, animation (an animation id), playbackRate, automaticSuccessor (state id or
                                         null), automaticBlendDuration (>= 0), transitions: [] (required, may be empty),
                                         flags?, minimumAdditionalRepetitions + maximumAdditionalRepetitions?,
                                         entryevents? exitevents?}]}]
     (`sub_1400FD9F0` camelCase mode: ids are numbers, not strings; a transition has target, destination, blendDuration,
     flags, weight, destinationOffset? exitOffset? exitMarker?). Blend animations are not read from an .osmodel and its
     options file's `editor` block gives only `constraints` and `attachments`.
Each case's meshes get materials c0, c1, ... with solid colours (COLOURS), so a frame shows which choice is drawn.
"""
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
COLOURS = [(230, 40, 40), (40, 200, 40), (40, 80, 230), (230, 200, 40), (200, 40, 200), (40, 200, 200)]


def quad(x0, y0, w, h, z=0.0):
    corners = [(x0, y0), (x0 + w, y0), (x0, y0 + h), (x0 + w, y0 + h)]
    uvs = [(0, 1), (1, 1), (0, 0), (1, 0)]
    return [(p[0], p[1], z, 0, 0, 1, t[0], t[1]) for p, t in zip(corners, uvs)], [0, 1, 2, 1, 3, 2]


def node(name, t=(0, 0, 0), parent=-1, r=(0, 0, 0, 1), s=(1, 1, 1)):
    return {'name': name, 'translation': list(t), 'rotation': list(r), 'scale': list(s), 'parent': parent}


def mesh(name, geometry, material):
    verts, indices = geometry
    return {'name': name, 'verts': verts, 'indices': indices,
            'submeshes': [{'material': material, 'firstIndex': 0, 'indexCount': len(indices)}]}


def trs(t=(0, 0, 0), r=(0, 0, 0, 1), s=(1, 1, 1)):
    return struct.pack('<10f', *t, *r, *s)


def animation(name, nodes, frames, fps, transforms, parents=None, selections=None, anim_id=1, loop=True, **extra):
    """transforms(f, n) -> trs bytes, parents(f, n) -> int, selections(f, n) -> int (-1 none)"""
    count = len(nodes)
    out = {'name': name, 'id': anim_id, 'framesPerSecond': fps, 'frameCount': frames, 'loop': loop,
           'bounds': {'min': [-200, -200, -200], 'max': [200, 200, 200]},
           'nodeTransforms': {'encoding': 'frame_major_float32_trs', 'nodeCount': count,
                              'data': b''.join(transforms(f, n) for f in range(frames) for n in range(count))},
           'parentSelections': {'encoding': 'frame_major_int16_parent_node_index', 'nodeCount': count,
                                'data': b''.join(struct.pack('<h', parents(f, n) if parents else nodes[n]['parent'])
                                                 for f in range(frames) for n in range(count))},
           'meshSelections': {'encoding': 'frame_major_int16_mesh_set_choice', 'nodeCount': count,
                              'data': b''.join(struct.pack('<h', selections(f, n) if selections else 0)
                                               for f in range(frames) for n in range(count))}}
    out.update(extra)
    return out


def write(path, nodes, meshes, mesh_sets, animations, materials, extra=None):
    blob = bytearray()

    def put(data):
        offset = len(blob)
        blob.extend(data)
        while len(blob) % 4:
            blob.append(0)
        return offset, len(data)

    out_meshes = []
    for m in meshes:
        colours = m.get('colors')
        if colours:
            vo, vl = put(b''.join(struct.pack('<12f', *v, *c) for v, c in zip(m['verts'], colours)))
        else:
            vo, vl = put(b''.join(struct.pack('<8f', *v) for v in m['verts']))
        io, il = put(struct.pack('<%dH' % len(m['indices']), *m['indices']))
        attributes = {'position': {'format': 'float32x3', 'byteOffset': 0},
                      'normal': {'format': 'float32x3', 'byteOffset': 12},
                      'uv0': {'format': 'float32x2', 'byteOffset': 24}}
        if colours:
            attributes['color0'] = {'format': 'float32x4', 'byteOffset': 32}
        out_meshes.append({'name': m['name'],
                           'vertexBuffer': {'buffer': 0, 'byteOffset': vo, 'byteLength': vl, 'vertexCount': len(m['verts']),
                                            'stride': 48 if colours else 32,
                                            'attributes': attributes},
                           'indexBuffer': {'buffer': 0, 'byteOffset': io, 'byteLength': il,
                                           'indexCount': len(m['indices']), 'format': 'uint16'},
                           'submeshes': m['submeshes']})
    anims = []
    for a in animations:
        a = json.loads(json.dumps({k: v for k, v in a.items() if k not in ('nodeTransforms', 'parentSelections', 'meshSelections')}))
        anims.append(a)
    for a, src in zip(anims, animations):
        for key in ('nodeTransforms', 'parentSelections', 'meshSelections'):
            block = dict(src[key])
            o, n = put(block.pop('data'))
            block.update({'buffer': 0, 'byteOffset': o, 'byteLength': n})
            a[key] = block
    base = os.path.splitext(os.path.basename(path))[0]
    open(os.path.join(os.path.dirname(path), base + '.bin'), 'wb').write(blob)
    doc = {'schema': 'openspace.model.v1', 'buffers': [{'uri': base + '.bin', 'byteLength': len(blob)}],
           'materials': materials, 'nodes': nodes, 'meshes': out_meshes, 'meshSets': mesh_sets, 'animations': anims}
    doc.update(extra or {})
    json.dump(doc, open(path, 'w'), indent=1)


def still(f, n):
    return trs()


CASES = {}
STILL = ('one', 'set_default')
# cases whose bones a script logs (scene x / y of an attachment on the bone every 0.25 s for 4.5 s),
# printed as text lines above the model: what typed block 2 (per sample parent tables) does to the bone matrices
BONE_LOG = {}
OPTIONS = {}


def case(fn):
    CASES[fn.__name__] = fn
    return fn


@case
def one():
    nodes = [node('root')]
    return nodes, [mesh('body', quad(-32, -32, 64, 64), 0)], [{'node': 0, 'meshes': [0]}], [animation('idle', nodes, 2, 1, still)]


@case
def set_default():
    """three choices on one node, defaultChoice 1, the clip selects nothing (-1)"""
    nodes = [node('root')]
    meshes = [mesh('m%d' % i, quad(-90 + 60 * i, -25, 50, 50), i) for i in range(3)]
    return nodes, meshes, [{'node': 0, 'meshes': [0, 1, 2], 'defaultChoice': 1}], [animation('idle', nodes, 2, 1, still)]


@case
def set_selected():
    """the clip selects choice 2 on every frame"""
    nodes = [node('root')]
    meshes = [mesh('m%d' % i, quad(-90 + 60 * i, -25, 50, 50), i) for i in range(3)]
    return (nodes, meshes, [{'node': 0, 'meshes': [0, 1, 2], 'defaultChoice': 1}],
            [animation('pick', nodes, 2, 1, still, selections=lambda f, n: 2)])


@case
def set_cycle():
    """choice 0, 1, 2, none over 8 s (2 s each), looping"""
    nodes = [node('root')]
    meshes = [mesh('m%d' % i, quad(-90 + 60 * i, -25, 50, 50), i) for i in range(3)]
    return (nodes, meshes, [{'node': 0, 'meshes': [0, 1, 2], 'defaultChoice': 0}],
            [animation('cycle', nodes, 4, 0.5, still, selections=lambda f, n: [0, 1, 2, -1][f])])


@case
def move():
    """the node slides right over 4 s and loops"""
    nodes = [node('root')]
    return (nodes, [mesh('body', quad(-25, -25, 50, 50), 0)], [{'node': 0, 'meshes': [0], 'defaultChoice': 0}],
            [animation('slide', nodes, 9, 2, lambda f, n: trs((-80 + 20 * f, 0, 0)))])


@case
def two_nodes():
    """a child node with its own mesh set, offset from the root, the root turns"""
    nodes = [node('root'), node('arm', (60, 0, 0), 0)]
    meshes = [mesh('body', quad(-25, -25, 50, 50), 0), mesh('hand', quad(-10, -10, 20, 20), 1)]
    import math

    def turn(f, n):
        if n == 1:
            return trs((60, 0, 0))
        a = math.radians(45 * f) / 2
        return trs(r=(0, 0, math.sin(a), math.cos(a)))
    return (nodes, meshes, [{'node': 0, 'meshes': [0], 'defaultChoice': 0}, {'node': 1, 'meshes': [1], 'defaultChoice': 0}],
            [animation('turn', nodes, 8, 1, turn)])


@case
def reparent():
    """node 2 hangs from node 0 for 2 s, then from node 1 for 2 s (parentSelections)"""
    nodes = [node('a', (-60, 0, 0)), node('b', (60, 0, 0)), node('c', (0, 40, 0), 0)]
    meshes = [mesh('ma', quad(-15, -15, 30, 30), 0), mesh('mb', quad(-15, -15, 30, 30), 1), mesh('mc', quad(-8, -8, 16, 16), 2)]

    def place(f, n):
        return trs(tuple(nodes[n]['translation']))
    return (nodes, meshes, [{'node': i, 'meshes': [i], 'defaultChoice': 0} for i in range(3)],
            [animation('swap', nodes, 2, 0.5, place, parents=lambda f, n: nodes[n]['parent'] if n != 2 else [0, 1][f])])


@case
def reparent2():
    """nodes c and d hang from a, then c from b, then d from b too (three parent tables over three frames)"""
    nodes = [node('a', (-60, 0, 0)), node('b', (60, 0, 0)), node('c', (0, 40, 0), 0), node('d', (0, -40, 0), 0)]
    meshes = [mesh('m%d' % i, quad(-8, -8, 16, 16), i % 3) for i in range(4)]

    def place(f, n):
        return trs(tuple(nodes[n]['translation']))
    table = [[-1, -1, 0, 0], [-1, -1, 1, 0], [-1, -1, 1, 1]]
    return (nodes, meshes, [{'node': i, 'meshes': [i], 'defaultChoice': 0} for i in range(4)],
            [animation('swap', nodes, 3, 0.5, place, parents=lambda f, n: table[f][n])])


@case
def reparent_root():
    """root motion on node c, which hangs from a (left) for 2 s and from b (right) for 2 s: the object steps right
    each time c changes parent, only with the per sample parent tables"""
    nodes = [node('a', (-60, 0, 0)), node('b', (60, 0, 0)), node('c', (0, 40, 0), 0)]
    meshes = [mesh('ma', quad(-15, -15, 30, 30), 0), mesh('mb', quad(-15, -15, 30, 30), 1), mesh('mc', quad(-8, -8, 16, 16), 2)]

    def place(f, n):
        return trs(tuple(nodes[n]['translation']))
    return (nodes, meshes, [{'node': i, 'meshes': [i], 'defaultChoice': 0} for i in range(3)],
            [animation('swap', nodes, 4, 1, place, parents=lambda f, n: nodes[n]['parent'] if n != 2 else [0, 0, 1, 1][f],
                       rootMotion={'node': 2, 'translation': [True, True, False], 'rotation': [False, False, False]})])


def _root_case(motion):
    def build():
        nodes = [node('root'), node('arm', (40, 0, 0), 0)]
        meshes = [mesh('body', quad(-25, -25, 50, 50), 0)]
        return (nodes, meshes, [{'node': 0, 'meshes': [0], 'defaultChoice': 0}],
                [animation('walk', nodes, 4, 2, lambda f, n: trs((10 * f, 0, 0)) if n == 0 else trs((40, 0, 0)),
                           rootMotion=motion)])
    return build


# compiler only (compare): the flag bits per axis, X / Z rotation and no axis refused, a node past the last one, null
CASES['root_yaw'] = _root_case({'node': 0, 'translation': [True, False, True], 'rotation': [False, True, False]})
CASES['root_xrot'] = _root_case({'node': 0, 'translation': [True, False, False], 'rotation': [True, False, False]})
CASES['root_none'] = _root_case({'node': 0, 'translation': [False, False, False], 'rotation': [False, False, False]})
CASES['root_badnode'] = _root_case({'node': 2, 'translation': [True, False, False], 'rotation': [False, False, False]})
CASES['root_null'] = _root_case(None)


def _endpoint_case(frames, loop, endpoint=None):
    def build():
        nodes = [node('root')]
        extra = {} if endpoint is None else {'endpoint': endpoint}
        return (nodes, [mesh('body', quad(-25, -25, 50, 50), 0)], [{'node': 0, 'meshes': [0], 'defaultChoice': 0}],
                [animation('slide', nodes, frames, 2, lambda f, n: trs((10 * f, 0, 0)), loop=loop, **extra)])
    return build


# compiler only: the sample and frame count rules of loop / endpoint (sub_1400F7E10)
for _name, _args in {'ep_single': (3, False), 'ep_one': (1, False), 'ep_one_loop': (1, True), 'ep_wrap': (3, True, 'wrap'),
                     'ep_hold': (3, False, 'hold'), 'ep_stored': (3, True, 'stored'), 'ep_stored_one': (1, True, 'stored'),
                     'ep_bad': (3, True, 'bounce'), 'ep_number': (3, True, 5)}.items():
    CASES[_name] = _endpoint_case(*_args)


def _rotation_case(rotation):
    def build():
        nodes = [node('root')]
        nodes[0]['rotation'] = rotation
        return (nodes, [mesh('body', quad(-25, -25, 50, 50), 0)], [{'node': 0, 'meshes': [0], 'defaultChoice': 0}],
                [animation('idle', nodes, 2, 1, still)])
    return build


# compiler only: node rotations it refuses (sub_1400F07B0) and one it normalises
for _name, _rotation in {'rot_zero': [0, 0, 0, 0], 'rot_tiny': [0.0002, 0, 0, 0.0001], 'rot_three': [0, 0, 1],
                         'rot_string': [0, 0, 0, '1'], 'rot_long': [0, 0, 2, 2],
                         'rot_turn': [0, 0, 0.70710678, 0.70710678], 'rot_small': [0, 0, 0.17364818, 0.98480775]}.items():
    CASES[_name] = _rotation_case(_rotation)


@case
def root_slide():
    """root motion along x: the root node slides 10 a frame at 2 fps over 4 frames and loops; the log times both rigs"""
    nodes = [node('root')]
    return (nodes, [mesh('body', quad(-25, -25, 50, 50), 0)], [{'node': 0, 'meshes': [0], 'defaultChoice': 0}],
            [animation('slide', nodes, 4, 2, lambda f, n: trs((10 * f, 0, 0)),
                       rootMotion={'node': 0, 'translation': [True, False, False], 'rotation': [False, False, False]})])
def _clip_case(taken=(), **extra):
    """one still clip with more keys, or without some"""
    def made():
        nodes, meshes, mesh_sets, animations = one()
        animations[0].update(extra)
        for key in taken:
            del animations[0][key]
        return nodes, meshes, mesh_sets, animations
    return made


CASES['events'] = _clip_case(events=[{'name': 'step', 'frame': 1}, {'name': 'late', 'frame': 2.5, 'type': 1, 'more': [1, {'b': 0.1, 'a': None}]},
                                     {'name': 7, 'frame': 1}, {'name': 'none'}, {'name': 'word', 'frame': '3'}, 'text',
                                     {'name': 'gr\u00fcn "x"', 'frame': 0}, {'name': '', 'frame': -4}])
CASES['source_index'] = _clip_case(('id',), sourceAnimationIndex=4)
CASES['no_id'] = _clip_case(('id',))
CASES['odd_id'] = _clip_case(id=-3, sourceAnimationIndex=6)
CASES['float_id'] = _clip_case(id=5.0)
CASES['zero_id'] = _clip_case(id=0)
CASES['root_child'] = _root_case({'node': 1, 'translation': [False, True, False], 'rotation': [False, False, False]})


BONE_LOG['reparent'] = ['c']
BONE_LOG['root_slide'] = ['root']
BONE_LOG['reparent_root'] = ['c']
BONE_LOG['reparent2'] = ['c', 'd']
IDENTITY = '1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1'


def bone_log_options(bones):
    return {'skinning': True, 'editor': {'attachments': [{'name': 'at_' + b, 'bone': b, 'transform': IDENTITY}
                                                         for b in bones]}}


for _name, _bones in BONE_LOG.items():
    OPTIONS[_name] = bone_log_options(_bones)


BILLBOARD = {'mode': 'view_rotation', 'localToMesh': [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]],
             'matrixLayout': 'row_major', 'coordinateSpace': 'exported_mesh_local', 'facingMode': 'view_direction',
             'alignmentMode': 'free', 'upSpace': 'camera', 'sizeMode': 'world', 'inheritScale': True,
             'rotationOffset': [0, 0, 0, 1], 'lightingNormalFactor': 0.0, 'bounds': {'center': [0, 0, 0], 'radius': 40}}
ANGLES = {}


@case
def billboard():
    """a plain quad (red, left) and a billboard quad (green, right), the model turned 60 degrees about y"""
    nodes = [node('root'), node('side', parent=0)]
    plain = mesh('plain', quad(-80, -25, 50, 50), 0)
    board = mesh('board', quad(30, -25, 50, 50), 1)
    board['submeshes'][0]['billboard'] = dict(BILLBOARD)
    return (nodes, [plain, board], [{'node': 0, 'meshes': [0], 'defaultChoice': 0}, {'node': 1, 'meshes': [1], 'defaultChoice': 0}],
            [animation('idle', nodes, 2, 1, still)])


ANGLES['billboard'] = '0 1.0472 0'


def billboard_case(settings):
    nodes = [node('root'), node('side', parent=0)]
    plain = mesh('plain', quad(-80, -25, 50, 50), 0)
    board = mesh('board', quad(30, -25, 50, 50), 1)
    board['submeshes'][0]['billboard'] = dict(BILLBOARD, **settings)
    return (nodes, [plain, board], [{'node': 0, 'meshes': [0], 'defaultChoice': 0}, {'node': 1, 'meshes': [1], 'defaultChoice': 0}],
            [animation('idle', nodes, 2, 1, still)])


@case
def billboard_axial():
    """axial about the model's y axis, the model tilted about x and y"""
    return billboard_case({'mode': 'raymap_camera_pos', 'facingMode': 'view_position', 'alignmentMode': 'axial', 'upSpace': 'model', 'upAxis': [0, 1, 0]})


ANGLES['billboard_axial'] = '0.7 0.9 0'


@case
def billboard_constraint():
    """a bone constraint in the options file on the billboard's leaf bone and on the root: does an .osmodel take them"""
    return billboard_case({})


TIED = {'editor': {'constraints': [{'bone': 'side', 'config': {}}, {'bone': 'root', 'config': {'s': 7}}],
                   'attachments': [{'name': 'hand', 'bone': 'side', 'transform': '1 0 0 0 0 1 0 0 0 0 1 0 5 6 7 1'}]}}
OPTIONS['billboard_constraint'] = TIED


def tied_board(settings, side=None, second=None):
    nodes = [node('root', (3, 4, 5)), side or node('side', (10, -20, 6), 0, (0.2, 0.1, 0.3, 0.9), (1.5, 0.5, 2))]
    meshes = [mesh('plain', quad(-80, -25, 50, 50), 0), mesh('board', quad(30, -25, 50, 50, 4), 1)]
    if settings is not None:
        meshes[1]['submeshes'][0]['billboard'] = dict(BILLBOARD, **settings)
    sets = [{'node': 0, 'meshes': [0], 'defaultChoice': 0}, {'node': 1, 'meshes': [1], 'defaultChoice': 0}]
    if second:
        meshes.append(mesh('more', quad(*second), 0))
        nodes.append(node('third', (1, 2, 3), 1, (0, 0.5, 0, 0.9)))
        sets.append({'node': 2, 'meshes': [2], 'defaultChoice': 0})
    return nodes, meshes, sets, [animation('idle', nodes, 2, 1, still)]


BENT = [[0.8, 0.3, 0, 12], [-0.3, 1.2, 0.1, -7], [0, 0.2, 0.7, 3], [0, 0, 0, 1]]
AXIAL = {'mode': 'raymap_camera_pos', 'facingMode': 'view_position', 'alignmentMode': 'axial', 'upSpace': 'model'}
for _name, _build in {
        'tied_plain': lambda: tied_board(None),
        'tied_free': lambda: tied_board({}),
        'tied_centre': lambda: tied_board({'bounds': {'center': [55, 0, 4], 'radius': 40}}),
        'tied_bent': lambda: tied_board({'localToMesh': BENT}),
        'tied_axial': lambda: tied_board(dict(AXIAL, upAxis=[0, 1, 0])),
        'tied_axial_bent': lambda: tied_board(dict(AXIAL, upAxis=[0.6, 0, 0.8], localToMesh=BENT)),
        'tied_two': lambda: tied_board({'localToMesh': BENT}, second=(-200, 10, 30, 30))}.items():
    CASES[_name] = _build
    OPTIONS[_name] = TIED


@case
def billboard_tilted():
    """the plain billboard case with the model tilted about all axes"""
    return billboard_case({})


ANGLES['billboard_tilted'] = '0.7 0.9 0.3'


def tinted(name, x0, material, colour_of):
    geometry = quad(x0, -25, 50, 50)
    m = mesh(name, geometry, material)
    m['colors'] = [colour_of(k) for k in range(len(geometry[0]))]
    return m


CORNERS = [(1.0, 0.0, 0.0, 1.0), (0.0, 1.0, 0.0, 1.0), (0.0, 0.0, 1.0, 1.0), (1.0, 1.0, 1.0, 1.0)]


def colour_case(colour_of):
    nodes = [node('root')]
    return nodes, [tinted('tinted', -60, 0, colour_of)], [{'node': 0, 'meshes': [0]}], [animation('idle', nodes, 2, 1, still)]


@case
def colors_on():
    """vertex colours with the options' vertexcolors"""
    return colour_case(lambda k: CORNERS[k])


OPTIONS['colors_on'] = {'vertexcolors': True}


@case
def colors_off():
    """the same colours without the option"""
    return colour_case(lambda k: CORNERS[k])


@case
def colors_alpha():
    """colours with alpha below 1 and between the 255 steps"""
    return colour_case(lambda k: (0.123, 0.5, 0.999, 0.25 + 0.2 * k))


OPTIONS['colors_alpha'] = {'vertexcolors': True}


@case
def colors_mixed():
    """a tinted mesh and one without colours, option on"""
    nodes = [node('root'), node('other', parent=0)]
    meshes = [tinted('tinted', -60, 0, lambda k: CORNERS[k]), mesh('plain', quad(10, -25, 50, 50), 1)]
    return nodes, meshes, [{'node': 0, 'meshes': [0]}, {'node': 1, 'meshes': [1]}], [animation('idle', nodes, 2, 1, still)]


OPTIONS['colors_mixed'] = {'vertexcolors': True}


@case
def colors_plain_on():
    """no mesh has colours, option on"""
    return CASES['one']()


OPTIONS['colors_plain_on'] = {'vertexcolors': True}


@case
def colors_over():
    """a colour above 1 (refused?)"""
    return colour_case(lambda k: (1.5, 0.0, 0.0, 1.0))


OPTIONS['colors_over'] = {'vertexcolors': True}


@case
def colors_over_off():
    """a colour above 1 without the option"""
    return colour_case(lambda k: (1.5, 0.0, 0.0, 1.0))


LAYERS = {}
TOP = {}


def two_clips(frames=2):
    """clip 1 picks choice 0 (red), clip 2 choice 2 (blue), the default is choice 1 (green)"""
    nodes = [node('root')]
    meshes = [mesh('m%d' % i, quad(-90 + 60 * i, -25, 50, 50), i) for i in range(3)]
    return (nodes, meshes, [{'node': 0, 'meshes': [0, 1, 2], 'defaultChoice': 1}],
            [animation('a', nodes, frames, 1, still, selections=lambda f, n: 0, anim_id=1),
             animation('b', nodes, frames, 1, still, selections=lambda f, n: 2, anim_id=2)])


# a state machine in the .osmodel (see the module docstring): state A plays clip 1 (red), B clip 2 (blue), A goes on to B
# at its end with a 1 s crossfade
CASES['machine'] = two_clips
TOP['machine'] = {'animationStateMachines': [
    {'id': 100, 'name': 'main', 'defaultTarget': 300, 'targets': [{'id': 300, 'name': 'start', 'entryState': 101}],
     'states': [{'id': 101, 'name': 'A', 'animation': 1, 'playbackRate': 1, 'automaticSuccessor': 102,
                 'automaticBlendDuration': 1.0, 'transitions': []},
                {'id': 102, 'name': 'B', 'animation': 2, 'playbackRate': 1, 'automaticSuccessor': None,
                 'automaticBlendDuration': 0.0, 'transitions': []}]}]}
LAYERS['machine'] = {'additive': False, 'statemachine': 100, 'target': 300, 'parameters': [], 'blend': 1.0, 'blendin': False,
                     'blendout': False, 'blendtime': 0.5, 'id': 81, 'name': 'machine', 'rate': 1.0, 'visible': True}


# the same with clips of 6 s, a 6 s crossfade from the end of A (longer than a clip is cut) and the scene time below the
# model: red goes to blue at 9 s, when B's eased share is half
CASES['machine_slow'] = lambda: two_clips(6)
TOP['machine_slow'] = json.loads(json.dumps(TOP['machine']))
TOP['machine_slow']['animationStateMachines'][0]['states'][0]['automaticBlendDuration'] = 6.0
LAYERS['machine_slow'] = LAYERS['machine']
CLOCK = ('machine_slow',)


def swap_nodes(b_turn=0.0, b_scale=(1, 1, 1)):
    half = math.radians(b_turn) / 2
    return [node('a', (-60, 0, 0)), node('b', (60, 0, 0), -1, (0, 0, math.sin(half), math.cos(half)), b_scale),
            node('c', (0, 40, 0), 0), node('d', (20, 0, 0), 2)]


def swap_case(nodes, clips):
    """c (and d on it) hangs from a or b; clips: one list of c's parents per clip, two frames a clip"""
    def place(f, n):
        return trs(tuple(nodes[n]['translation']), tuple(nodes[n]['rotation']), tuple(nodes[n]['scale']))

    def build():
        meshes = [mesh('m%d' % i, quad(-8, -8, 16, 16), i) for i in range(4)]
        return (nodes, meshes, [{'node': i, 'meshes': [i], 'defaultChoice': 0} for i in range(4)],
                [animation('swap%d' % k, nodes, 2, 0.5, place, anim_id=k + 1,
                           parents=lambda f, n, held=held: held[f] if n == 2 else nodes[n]['parent'])
                 for k, held in enumerate(clips)])
    return build


# the pose with parent tables (wallpaper64 2.9.72 `sub_1402FFC00`): a clip at half weight whose c hangs from b while the
# model's own hangs from a, plain, under a turned and unevenly scaled b, over a full layer, and two clips crossfading
TURNED = swap_nodes(90, (2, 0.5, 1))
CASES['swap_full'] = swap_case(TURNED, [[0, 1]])
CASES['swap_half'] = swap_case(swap_nodes(), [[0, 1]])
CASES['swap_half_turned'] = swap_case(TURNED, [[0, 1]])
CASES['swap_over'] = swap_case(TURNED, [[1, 1], [0, 1]])
CASES['swap_back'] = swap_case(TURNED, [[1, 1], [0, 0], [1, 1]])
CASES['swap_fade'] = swap_case(TURNED, [[0, 0], [1, 1]])


def clip_layer(animation_id, blend, additive=False):
    return {'additive': additive, 'animation': animation_id, 'blend': blend, 'blendin': False, 'blendout': False,
            'blendtime': 0.5, 'id': 80 + animation_id, 'name': 'clip%d' % animation_id, 'rate': 1.0, 'visible': True}


LAYERS['swap_half'] = clip_layer(1, 0.5)
LAYERS['swap_half_turned'] = clip_layer(1, 0.3)
LAYERS['swap_over'] = [clip_layer(1, 1.0), clip_layer(2, 0.4)]
LAYERS['swap_back'] = [clip_layer(1, 0.6), clip_layer(2, 0.7), clip_layer(3, 0.25)]
TOP['swap_fade'] = TOP['machine']
LAYERS['swap_fade'] = LAYERS['machine']

# bone physics on a turned bone under an unevenly scaled parent, gravity pulls it to a resting place
PULLED = {'t': True, 'r': False, 'ge': True, 'm': 60, 'gd': '1 -1 0', 'tm': 200, 'ts': 60, 'tf': 20, 'ti': 30, 'tax': True,
          'tay': True, 'taz': False, 'se': True, 're': False, 'a': '1 0 0', 'rs': 200, 'rf': 20, 'ri': 30, 's': 60}
CASES['pull_scaled'] = swap_case(TURNED, [[1, 1]])
CASES['pull_half'] = swap_case(TURNED, [[1, 1]])
LAYERS['pull_half'] = clip_layer(1, 0.5)
SWUNG = dict(PULLED, t=False, r=True, gd='1 -1 0', rs=50, la=True, lamin='0 0 -0.6', lamax='0 0 0.6', rax=False, ray=False,
             raz=True)
CASES['swing_scaled'] = swap_case(TURNED, [[1, 1]])
CASES['swing_half'] = swap_case(TURNED, [[1, 1]])
LAYERS['swing_half'] = clip_layer(1, 0.5)
for _name in [n for n in CASES if n.startswith(('swap_', 'pull_', 'swing_'))]:
    BONE_LOG[_name] = ['c', 'd']
    OPTIONS[_name] = bone_log_options(['c', 'd'])
for _name in ('pull_scaled', 'pull_half', 'swing_scaled', 'swing_half'):
    OPTIONS[_name]['editor']['constraints'] = [{'bone': 'c', 'config': SWUNG if 'swing' in _name else PULLED}]


def compile_case(name, out_mdl):
    nodes, meshes, mesh_sets, animations = CASES[name]()
    colours = max(m['submeshes'][0]['material'] for m in meshes) + 1
    materials = [{'name': 'c%d' % i, 'albedoTexture': 'c%d.png' % i} for i in range(colours)]
    work = tempfile.mkdtemp()
    try:
        os.makedirs(work + '/models')
        os.makedirs(work + '/materials')
        write(work + '/models/%s.osmodel' % name, nodes, meshes, mesh_sets, animations, materials, TOP.get(name))
        json.dump(dict({'normals': True, 'tangentspace': True}, **OPTIONS.get(name, {})),
                  open(work + '/models/%s.json' % name, 'w'))
        r = subprocess.run([COMPILE, 'mdl', work + '/models/%s.osmodel' % name, out_mdl], capture_output=True, text=True)
        if not os.path.exists(out_mdl):
            raise SystemExit('%s: the compiler refused it: %s' % (name, (r.stdout + r.stderr).strip().splitlines()[-3:]))
        shutil.copy(work + '/models/%s.osmodel' % name, out_mdl + '.osmodel')
        shutil.copy(work + '/models/%s.bin' % name, os.path.join(os.path.dirname(out_mdl), name + '.bin'))
        shutil.copy(work + '/models/%s.json' % name, out_mdl + '.json')
    finally:
        shutil.rmtree(work)
    return colours


BONE_SCRIPT = """
'use strict';
const names = %s;
const lines = names.map(n => n + ':').concat(['fr:']);
let next = 0;
export function update(value) {
  const model = thisScene.getLayer('model');
  try {
    if (engine.runtime >= next && next <= 4.5) {
      names.forEach((n, i) => {
        const index = model.getAttachmentIndex('at_' + n);
        const o = model.getAttachmentOrigin(index);
        lines[i] += index < 0 ? ' none' : ' ' + Math.round(o.x) + ',' + Math.round(o.y);
      });
      const layer = model.getAnimationLayer(0);
      lines[names.length] += ' ' + (layer ? layer.getFrame().toFixed(2) : 'x');
      next += 0.25;
    }
  } catch (e) { lines[0] = 'THROW ' + e.message; }
  shared.lines = lines;
  return value;
}
"""
LOG_TEXT = """
'use strict';
export function update(value) { const l = (shared.lines || [])[%d] || '-'; return l.slice(0, 120); }
"""


def colour_texture(out, i):
    tex = os.path.join(out, '.colours', 'c%d.tex' % i)
    if not os.path.exists(tex):
        os.makedirs(os.path.dirname(tex), exist_ok=True)
        png = tex[:-4] + '.png'
        Image.fromarray(np.full((8, 8, 4), (*COLOURS[i], 255), dtype=np.uint8)).save(png)
        subprocess.run([COMPILE, 'tex', png, tex], check=True, capture_output=True)
        os.unlink(png)
    return tex


def make(out, name):
    root = os.path.join(out, name)
    os.makedirs(root + '/models', exist_ok=True)
    os.makedirs(root + '/materials/models', exist_ok=True)
    colours = compile_case(name, root + '/models/%s.mdl' % name)
    for i in range(colours):
        shutil.copy(colour_texture(out, i), root + '/materials/models/c%d.tex' % i)
        json.dump({'passes': [{'blending': 'normal', 'cullmode': 'nocull', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                               'shader': 'generic2', 'textures': ['models/c%d' % i]}]},
                  open(root + '/materials/models/c%d.json' % i, 'w'), indent=1)
        # what WE's editor writes for a billboard submesh's material (`<material>_billboard`)
        json.dump({'passes': [{'blending': 'normal', 'cullmode': 'nocull', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                               'shader': 'billboard4', 'combos': {'SPRITE': 0, 'LIGHTING': 0},
                               'textures': ['models/c%d' % i]}]},
                  open(root + '/materials/models/c%d_billboard.json' % i, 'w'), indent=1)
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'osmodel ' + name, 'general': {'properties': {}}},
              open(root + '/project.json', 'w'))
    objects = [{'id': 1, 'name': 'model', 'model': 'models/%s.mdl' % name, 'origin': '0 0 0', 'angles': ANGLES.get(name, '0 0 0'),
                'scale': '1 1 1', 'visible': True}]
    if name in LAYERS:
        layers = LAYERS[name]
        objects[0]['animationlayers'] = layers if isinstance(layers, list) else [layers]
    elif name not in STILL:
        objects[0]['animationlayers'] = [{'additive': False, 'animation': 1, 'blend': 1.0, 'blendin': False, 'blendout': False,
                                          'blendtime': 0.5, 'id': 81, 'name': 'clip', 'rate': 1.0, 'visible': True}]
    if name in BONE_LOG:
        assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
        os.makedirs(root + '/fonts', exist_ok=True)
        shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', root + '/fonts/mono.ttf')
        objects.append({'id': 2, 'name': 'log', 'origin': '0 0 0',
                        'visible': {'script': BONE_SCRIPT % json.dumps(BONE_LOG[name]), 'value': True}})
        for i in range(len(BONE_LOG[name]) * 3 + 3):
            objects.append({'id': 10 + i, 'name': 'line%d' % i, 'origin': '5 %d 0' % (262 - 9 * i), 'visible': True,
                            'text': {'script': LOG_TEXT.replace('%d', str(i // 3)).replace("slice(0, 120)", "slice(%d, %d)" % (i % 3 * 72, i % 3 * 72 + 72)),
                                     'value': '-'},
                            'font': 'fonts/mono.ttf', 'pointsize': 3.2, 'color': '1 1 1', 'alpha': 1.0,
                            'horizontalalign': 'left', 'verticalalign': 'center', 'padding': 0, 'size': '470 9'})
        objects[0]['origin'] = '240 100 0'
    if name in CLOCK:
        assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
        os.makedirs(root + '/fonts', exist_ok=True)
        shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', root + '/fonts/mono.ttf')
        script = "'use strict';\nexport function update() { return engine.runtime.toFixed(1); }\n"
        objects.append({'id': 2, 'name': 'clock', 'origin': '240 40 0', 'visible': True, 'text': {'script': script, 'value': '-'},
                        'font': 'fonts/mono.ttf', 'pointsize': 12, 'color': '1 1 1', 'alpha': 1.0, 'horizontalalign': 'center',
                        'verticalalign': 'center', 'padding': 0, 'size': '200 40'})
        objects[0]['origin'] = '240 210 0'
    ortho = {'width': 480, 'height': 270} if name in BONE_LOG or name in CLOCK else None
    json.dump({'version': 3, 'camera': {'center': '0 0 -1', 'eye': '0 0 0', 'up': '0 1 0'} if ortho else
               {'center': '0 0 0', 'eye': '0 0 300', 'up': '0 1 0'},
               'general': {'orthogonalprojection': ortho, 'fov': 50.0, 'nearz': 1, 'farz': 1000.0,
                           'clearcolor': '0.1 0.1 0.1', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '1 1 1', 'skylightcolor': '0 0 0'},
               'objects': objects}, open(root + '/scene.json', 'w'), indent=1)


def shadow_scene(out, name, angles, cast=True, suffix='_shadow', light='ldirectional'):
    """the case's model (made by `make` into <out>/<name>) with castshadow in light_types.py's lit scene under a shadowed
    directional light: <out>/<name>_shadow"""
    sys.path.insert(0, HERE)
    import light_types
    root = os.path.join(out, name + suffix)
    os.makedirs(root, exist_ok=True)
    light_types.make(root, light, shadow=True, lightconfig=True, lit_bg=True)
    shutil.copytree(os.path.join(out, name, 'models'), root + '/models', dirs_exist_ok=True)
    shutil.copytree(os.path.join(out, name, 'materials', 'models'), root + '/materials/models', dirs_exist_ok=True)
    scene = json.load(open(root + '/scene.json'))
    scene['objects'] = [o for o in scene['objects'] if o.get('name') != 'caster']
    for o in scene['objects']:
        if o.get('name') == 'l1':
            o.update({'cascadedistance0': 1500.0, 'cascadedistance1': 3000.0, 'cascadedistance2': 6000.0})
    scene['objects'].append({'id': 80, 'name': 'model', 'model': 'models/%s.mdl' % name, 'origin': '1000 450 500',
                             'scale': '4 4 4', 'angles': angles, 'visible': True, 'castshadow': cast,
                             'locktransforms': False, 'parallaxDepth': '0 0'})
    json.dump(scene, open(root + '/scene.json', 'w'), indent=1)


def random_case(seed):
    """random nodes (turned, scaled, nested), triangle meshes with arbitrary normals and uvs split in submeshes, mesh
    sets with random defaults, clips that loop or hold with random transforms and choices"""
    import math
    import random
    rnd = random.Random(seed)

    def unit_quat():
        q = [rnd.gauss(0, 1) for _ in range(4)]
        length = math.sqrt(sum(v * v for v in q))
        return tuple(round(v / length, 4) for v in q)

    nodes = []
    for i in range(rnd.randint(1, 4)):
        nodes.append(node('n%d' % i, tuple(round(rnd.uniform(-50, 50), 2) for _ in range(3)), rnd.randint(-1, i - 1) if i else -1,
                          unit_quat() if rnd.random() < 0.7 else (0, 0, 0, 1),
                          tuple(round(rnd.uniform(0.5, 2), 2) for _ in range(3)) if rnd.random() < 0.5 else (1, 1, 1)))
    meshes = []
    for m in range(rnd.randint(1, 4)):
        verts = []
        for _ in range(rnd.randint(3, 9)):
            n = [rnd.gauss(0, 1) for _ in range(3)]
            length = math.sqrt(sum(v * v for v in n)) or 1
            verts.append(tuple(round(rnd.uniform(-30, 30), 2) for _ in range(3)) + tuple(round(v / length, 4) for v in n)
                         + (round(rnd.random(), 3), round(rnd.random(), 3)))
        indices = [rnd.randrange(len(verts)) for _ in range(3 * rnd.randint(1, 6))]
        entry = {'name': 'm%d' % m, 'verts': verts, 'indices': indices}
        cut = 3 * rnd.randint(0, len(indices) // 3)
        parts = [(0, cut), (cut, len(indices) - cut)] if 0 < cut < len(indices) else [(0, len(indices))]
        entry['submeshes'] = [{'material': rnd.randint(0, 2), 'firstIndex': a, 'indexCount': b} for a, b in parts]
        meshes.append(entry)
    order = list(range(len(meshes)))
    rnd.shuffle(order)
    sets, used = [], 0
    for i in range(len(nodes)):
        take = order[used:used + rnd.randint(1, 2)] if used < len(order) else []
        used += len(take)
        if take:
            entry = {'node': i, 'meshes': take}
            if rnd.random() < 0.7:
                entry['defaultChoice'] = rnd.randrange(len(take))
            sets.append(entry)
    for m in order[used:]:
        sets[0]['meshes'].append(m)

    animations = []
    for k in range(rnd.randint(1, 2)):
        frames = rnd.randint(2, 5)
        cache = {}

        def transforms(f, n, cache=cache):
            if (f, n) not in cache:
                cache[f, n] = trs(tuple(round(rnd.uniform(-40, 40), 2) for _ in range(3)), unit_quat(),
                                  tuple(round(rnd.uniform(0.5, 2), 2) for _ in range(3)))
            return cache[f, n]
        picks = {}

        def selections(f, n, picks=picks):
            if (f, n) not in picks:
                options = [len(s_['meshes']) for s_ in sets if s_['node'] == n]
                picks[f, n] = rnd.randint(-1, options[0] - 1) if options else 0
            return picks[f, n]
        animations.append(animation('a%d' % k, nodes, frames, rnd.choice([1, 2.5, 30]), transforms, selections=selections,
                                    anim_id=k + 1, loop=rnd.random() < 0.6))
    return nodes, meshes, sets, animations


def compare(out, name):
    if name.startswith('random'):
        seed = int(name[6:])
        CASES[name] = lambda: random_case(seed)
    real = os.path.join(out, name + '.mdl')
    tool = os.environ.get('LWE_EDITOR_TOOL', os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool'))
    mine = os.path.join(out, name + '.mine.mdl')
    try:
        compile_case(name, real)
    except SystemExit as refused:
        # the same source through ours: refusing it as well is agreement
        nodes, meshes, mesh_sets, animations = CASES[name]()
        colours = max(m['submeshes'][0]['material'] for m in meshes) + 1
        source = os.path.join(out, name + '.refused.osmodel')
        write(source, nodes, meshes, mesh_sets, animations,
              [{'name': 'c%d' % i, 'albedoTexture': 'c%d.png' % i} for i in range(colours)], TOP.get(name))
        json.dump(dict({'normals': True, 'tangentspace': True}, **OPTIONS.get(name, {})), open(source + '.json', 'w'))
        run = subprocess.run([tool, 'osmdl', source, mine, 'materials/models', source + '.json'], capture_output=True, text=True)
        if run.returncode == 1:
            print('%-14s both refuse' % name)
            return True
        print('%-14s ours ended with %d on what the compiler refused: %s' % (name, run.returncode, refused))
        return False
    run = subprocess.run([tool, 'osmdl', real + '.osmodel', mine, 'materials/models', real + '.json'],
                         capture_output=True, text=True)
    if run.returncode != 0:
        print('%-14s ours failed: %s' % (name, run.stderr.strip()[:200]))
        return False
    a, b = open(real, 'rb').read(), open(mine, 'rb').read()
    if a == b:
        print('%-14s identical' % name)
        return True
    first = next((k for k in range(min(len(a), len(b))) if a[k] != b[k]), min(len(a), len(b)))
    print('%-14s DIFFERS at %d (%d vs %d bytes)' % (name, first, len(a), len(b)))
    return False


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 4 and a[1] == 'shadow':
        light = os.environ.get('OSMODEL_LIGHT', 'ldirectional')
        tag = '' if light == 'ldirectional' else '_' + light
        shadow_scene(a[2], a[3], a[4] if len(a) > 4 else '0 1.0472 0', True, tag + '_shadow', light)
        shadow_scene(a[2], a[3], a[4] if len(a) > 4 else '0 1.0472 0', False, tag + '_noshadow', light)
        sys.exit(0)
    if len(a) >= 3 and a[1] == 'compare':
        os.makedirs(a[2], exist_ok=True)
        results = [compare(a[2], n) for n in a[3:] or list(CASES)]
        print('%d of %d as in WE' % (results.count(True), len(results)))
        sys.exit(0)
    if len(a) >= 3 and a[1] in ('make', 'compile'):
        os.makedirs(a[2], exist_ok=True)
        for n in a[3:] or list(CASES):
            if a[1] == 'make':
                make(a[2], n)
            else:
                compile_case(n, os.path.join(a[2], n + '.mdl'))
            print(n)
    else:
        sys.exit(__doc__)

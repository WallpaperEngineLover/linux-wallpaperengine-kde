#!/usr/bin/env python3
"""compile_skel.py [work dir] [case ...]: rigged and animated FBX files (skel_fbx.py) through the real resourcecompiler64.exe -mdl and through
lwe-editor-tool skelmdl (the port: FBXConverter skins and animations, Assimp's post processing, the compiler's bones and clips), compared byte for
byte. Prints one line a case and, for a case that differs, the first differing lines of mdl_dump.py and of the scene compare. Needs the WineHQ 11.0
rig (see we_compile.sh) and a built lwe-editor-tool.
"""
import copy
import io
import json
import math
import os
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import skel_fbx  # noqa: E402

COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.environ.get('LWE_EDITOR_TOOL', os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool'))
DUMP = os.path.join(HERE, 'mdl_dump.py')
SCENE = os.path.join(HERE, 'compare_skel_scene.sh')
ENV = dict(os.environ, WE_PREFIX=os.environ.get('WE_PREFIX', os.path.expanduser('~/.local/share/we_live/wineprefix11')),
           WE_WINE=os.environ.get('WE_WINE', os.path.expanduser('~/.local/share/wine11/opt/wine-stable/bin/wine')))


def chain(count, step=1.0):
    return [dict(name='b%d' % i, parent=i - 1 if i else None, t=(0, step if i else 0, 0)) for i in range(count)]


def strip_scene(bones, anims=None, **extra):
    strip = skel_fbx.quad_strip(max(2, len(bones)), 1.0, 1.0, len(bones))
    scene = dict(bones=bones, meshes=[dict(name='body', parent=None, **strip)], stacks=anims or {})
    scene.update(extra)
    return scene


def compile_scene(out, name, scene, options):
    """<out>/models/<name>.mdl by the real compiler"""
    folder = os.path.join(out, '_compile', 'models', name)
    os.makedirs(folder, exist_ok=True)
    fbx = os.path.join(folder, name + '.fbx')
    open(fbx, 'wb').write(skel_fbx.build(scene, binary=True))
    json.dump(options, open(os.path.join(folder, name + '.json'), 'w'))
    os.makedirs(os.path.join(out, 'models'), exist_ok=True)
    target = os.path.join(out, 'models', name + '.mdl')
    result = subprocess.run([COMPILE, 'mdl', fbx, target], capture_output=True, text=True, env=ENV, timeout=300)
    if not os.path.exists(target):
        sys.exit('compile failed: ' + result.stdout[-500:] + result.stderr[-500:])


def spin(axis, degrees, keys=3, span=1.0):
    out = []
    for k in range(keys):
        v = [0, 0, 0]
        v[axis] = degrees * (k % 2)
        out.append((span * k / (keys - 1), v[0], v[1], v[2]))
    return out


def cases():
    out = {}
    out['base'] = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    for axis, name in enumerate('xyz'):
        out['rot_' + name] = strip_scene(chain(3), {'turn': {'b1': {'R': spin(axis, 55)}}})
    out['rot_xyz'] = strip_scene(chain(3), {'turn': {'b1': {'R': [(0, 0, 0, 0), (0.5, 30, 20, 50), (1, -40, 70, 10)]}}})
    out['rot_big'] = strip_scene(chain(3), {'turn': {'b1': {'R': [(0, 0, 0, 0), (0.5, 170, 0, 0), (1, 350, 0, 0), (1.5, 530, 20, -30)]}}})
    out['trans'] = strip_scene(chain(3), {'move': {'b2': {'T': [(0, 0, 1, 0), (0.5, 0.5, 1.5, 0.25), (1, 0, 1, 0)]}}})
    out['scale'] = strip_scene(chain(3), {'grow': {'b1': {'S': [(0, 1, 1, 1), (0.5, 1.5, 2, 0.5), (1, 1, 1, 1)]}}})
    out['trs'] = strip_scene(chain(3), {'all': {'b1': {'T': [(0, 0, 1, 0), (1, 1, 1, 0)], 'R': spin(2, 30), 'S': [(0, 1, 1, 1), (1, 2, 2, 2)]}}})
    # model option "separatedtrs" (WE 2.9 Model Editor "Transform composition"): only the v26 tail flag 2 changes
    for name, value in (('separated', 'true'), ('separated_off', 'false')):
        out[name] = strip_scene(chain(3), {'squash': {'b1': {'S': [(0, 1, 1, 1), (0.5, 2, 0.5, 1), (1, 1, 1, 1)]},
                                                     'b2': {'R': spin(2, 45)}}})
        out[name]['json'] = ', "separatedtrs": %s' % value
    out['two_clips'] = strip_scene(chain(3), {'a': {'b1': {'R': spin(2, 40)}}, 'b': {'b2': {'R': spin(0, -60, 4, 2.0)}}})
    out['fps30'] = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40, 3, 2.0)}}}, fps=6)
    out['fps60'] = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40, 3, 1.0)}}}, fps=3)
    out['offsets'] = strip_scene(chain(3), {'wave': {'b1': {'R': spin(2, 40)}}})
    out['offsets']['meshes'][0]['clusters'] = {
        0: ([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1], [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]),
        1: ([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1], [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 1]),
        2: ([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.5, -2, 0.25, 1], [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 2, 0, 1]),
    }
    out['mesh_node'] = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    out['mesh_node']['meshes'][0].update(t=(1, 2, 3), s=(2, 2, 2))
    # a mesh without texture coordinates under a rotated node (found with a Blender export): its tangents stay the default
    out['mesh_rot'] = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    out['mesh_rot']['meshes'][0].update(t=(1, 2, 3), r=(10, 30, 50), s=(2, 2, 2))
    out['mesh_rot']['meshes'][0].pop('uvs')
    out['noskin'] = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    out['noskin']['noskin'] = True
    # a clip of a single key has no length: the compiler keeps it with one frame per bone
    out['onekey'] = strip_scene(chain(3), {'pose': {'b1': {'R': [(0, 10, 20, 40)]}, 'b2': {'T': [(0, 0.5, 1, 0)]}}})
    out['onekey_late'] = strip_scene(chain(3), {'pose': {'b1': {'R': [(0.5, 0, 0, 40)]}}})
    out['onekey_pair'] = strip_scene(chain(3), {'pose': {'b1': {'R': [(0, 0, 0, 40)]}}, 'wave': {'b1': {'R': spin(2, 40)}}})
    out['onekey_close'] = strip_scene(chain(3), {'pose': {'b1': {'R': [(0, 0, 0, 40), (0.01, 0, 0, 50)]}}})
    out['tree'] = strip_scene(
        [dict(name='hip', parent=None), dict(name='spine', parent=0, t=(0, 1, 0)), dict(name='armL', parent=1, t=(-1, 1, 0)),
         dict(name='armR', parent=1, t=(1, 1, 0)), dict(name='head', parent=1, t=(0, 2, 0)), dict(name='legL', parent=0, t=(-0.5, -1, 0)),
         dict(name='legR', parent=0, t=(0.5, -1, 0))],
        {'idle': {'spine': {'R': spin(2, 10)}, 'armL': {'R': spin(2, 70)}, 'head': {'R': spin(1, 25)}}})
    out['many'] = strip_scene(
        [dict(name='bone_%02d' % i, parent=(i - 1) // 2 if i else None, t=(0.1 * i, 0.5, 0)) for i in range(40)],
        {'idle': {'bone_03': {'R': spin(2, 20)}, 'bone_17': {'R': spin(1, 30)}}})
    return more_cases(out)



def box_mesh(name, size=1.0, parent=None, weights=None, uvs=True, normals=True, **extra):
    """a box of six quads (or triangles when `tris`) around the origin"""
    h = size / 2
    corners = [(-h, -h, -h), (h, -h, -h), (h, h, -h), (-h, h, -h), (-h, -h, h), (h, -h, h), (h, h, h), (-h, h, h)]
    quads = [[0, 3, 2, 1], [4, 5, 6, 7], [0, 1, 5, 4], [2, 3, 7, 6], [1, 2, 6, 5], [3, 0, 4, 7]]
    if extra.pop('tris', False):
        quads = [q for quad in quads for q in ([quad[0], quad[1], quad[2]], [quad[0], quad[2], quad[3]])]
    mesh = dict(name=name, parent=parent, positions=corners, polygons=quads)
    if normals:
        mesh['normals'] = [tuple(v / (3 ** 0.5) for v in corners[i]) for q in quads for i in q]
    if uvs:
        mesh['uvs'] = [((corners[i][0] + h) / size, (corners[i][1] + h) / size) for q in quads for i in q]
    if weights is not None:
        mesh['weights'] = weights
    mesh.update(extra)
    return mesh


def more_cases(out):
    spinning = {'wave': {'b1': {'R': spin(2, 40)}}}
    scene = strip_scene(chain(3), spinning)
    scene['meshes'].append(box_mesh('rigid', 0.5, t=(2, 0, 0)))
    out['rigid_root'] = scene
    scene = strip_scene(chain(3), spinning)
    scene['meshes'].append(box_mesh('rigid_bone', 0.5, parent=1, t=(0, 0.5, 0)))
    out['rigid_bone'] = scene
    scene = strip_scene(chain(3), spinning)
    scene['meshes'].append(box_mesh('skinned2', 0.5, weights={1: [(v, 1.0) for v in range(8)]}, t=(2, 1, 0)))
    out['two_skinned'] = scene
    scene = strip_scene(chain(3), spinning)
    scene['meshes'].append(box_mesh('skinned2', 0.5, weights={1: [(v, 0.5) for v in range(8)], 2: [(v, 0.5) for v in range(8)]}, tris=True))
    out['tris'] = scene
    scene = strip_scene(chain(6), spinning)
    scene['meshes'][0]['weights'] = {b: [(v, round(random.Random(v * 7 + b).uniform(0.05, 1), 3)) for v in range(8)] for b in range(6)}
    out['many_weights'] = scene
    scene = strip_scene(chain(2), spinning)
    del scene['meshes'][0]['uvs']
    out['no_uv'] = scene
    scene = strip_scene(chain(2), spinning)
    del scene['meshes'][0]['normals']
    out['no_normals'] = scene
    scene = strip_scene(chain(2), spinning, materials=['red', 'blue'])
    scene['meshes'][0]['materials'] = [0, 1, 0]
    out['two_materials'] = scene
    scene = strip_scene(chain(3), {'wave': {'b1': {'R': spin(2, 40)}, 'b2': {'R': spin(0, 30)}}})
    scene['bones'][1].update(pre=(0, 0, 90))
    scene['bones'][2].update(order=4, r=(10, 20, 30))
    out['pre_order'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': [(0, 0, 0, 0), (1, 0, 0, 30), (2, 0, 0, 60), (3, 0, 0, 90)]}}})
    out['longer'] = scene
    scene = strip_scene(chain(4), spinning)
    scene['meshes'][0]['weights'] = {0: [(v, 1.0) for v in range(0, 4)], 3: [(v, 1.0) for v in range(4, 8)]}
    out['ancestor_only'] = scene
    scene = strip_scene(chain(3), spinning)
    scene['bones'][1].update(t=(0, 2, 0), r=(0, 0, 90), s=(2, 2, 2))
    scene['meshes'][0]['weights'] = {0: [(v, 1.0) for v in range(0, 4)], 2: [(v, 1.0) for v in range(4, 8)]}
    scene['meshes'][0]['clusters'] = {0: ([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1],) * 2,
                                      2: ([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -3, 0, 1], [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 3, 0, 1])}
    out['ancestor_xform'] = scene
    out['long_clip'] = strip_scene(chain(3), {'run': {'b1': {'R': [(i * 0.5, 0, 0, (i * 37) % 80) for i in range(121)]}}}, fps=3)

    scene = dict(bones=[], meshes=[box_mesh('spinner', 1.0)], stacks={'spin': {'spinner': {'R': spin(1, 120)}}})
    out['rigid_only'] = scene
    strip = skel_fbx.quad_strip(3, 1.0, 1.0, 3)
    strip['weights'] = {b + 1: w for b, w in strip['weights'].items()}
    scene = dict(bones=[dict(name='Armature', parent=None, s=(0.01, 0.01, 0.01), r=(-90, 0, 0))] + [dict(name='bone%d' % i, parent=i, t=(0, 100 if i else 0, 0)) for i in range(3)],
                 meshes=[dict(name='body', parent=None, **strip)], stacks={'idle': {'bone1': {'R': spin(2, 35)}}})
    out['armature'] = scene
    scene = strip_scene(chain(2), {'a': {'b1': {'R': [(0, 0, 0, 0), (1, 0, 0, 20), (3, 0, 0, 60)]}}})
    out['past_stop'] = scene
    scene = strip_scene(chain(3), {'a': {'b1': {'R': spin(2, 20), 'T': [(0, 0, 1, 0), (1, 0, 2, 0)]}}, 'b': {'b1': {'S': [(0, 1, 1, 1), (2, 2, 1, 1)]}, 'body': {'T': [(0, 0, 0, 0), (1, 1, 0, 0)]}}})
    out['clip_mix'] = scene
    scene = strip_scene(chain(2), spinning := {'wave': {'b1': {'R': spin(2, 40)}}}, materials=[dict(name='skin', texture='body.png'), dict(name='shirt', texture='cloth.png'), dict(name='skin2', texture='body.png')])
    scene['meshes'][0]['materials'] = [0, 1, 2]
    out['textured'] = scene
    scene = strip_scene(chain(2), spinning, materials=[dict(name='a', texture='a.png', color=(1, 0, 0)), dict(name='b', texture='a.png', color=(0, 1, 0))])
    scene['meshes'][0]['materials'] = [0, 1, 0]
    out['same_picture'] = scene
    scene = strip_scene(chain(2), spinning, materials=['plain', dict(name='other', color=(0.8, 0.2, 0.2))])
    scene['meshes'][0]['materials'] = [0, 1, 0]
    out['same_colour'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 50.0), (2, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 3: (0.2, 0, 0)})]
    out['morph1'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 50.0), (2, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 2.0, 0), 3: (0.2, 0, -1)})]
    out['morph_big'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 50.0), (2, 100.0)]}, 'frown': {'D': [(0, 100.0), (2, 0.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 3: (0.2, 0, 0)}), dict(name='frown', channel='frown', deltas={4: (0, -0.3, 0)})]
    out['morph_two'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)}, percent=60.0)]
    out['morph_static'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 50.0), (2, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 3: (0.2, 0, 0)}), dict(name='frown', channel='frown', deltas={4: (0, -0.3, 0)}, percent=30.0)]
    out['morph_half'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0.5, 20.0), (1.25, 70.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)})]
    out['morph_offset'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'frown': {'D': [(0, 80.0), (2, 10.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 3: (0.2, 0, 0)}), dict(name='frown', channel='frown', deltas={4: (0, -0.3, 0)})]
    out['morph_second'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 0.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)})]
    out['morph_zero'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}, 'second': {'b1': {'R': spin(0, 30)}, 'smile': {'D': [(0, 10.0), (1, 90.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)})]
    out['morph_clips'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}, 'grin': {'D': [(0, 100.0), (1, 0.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)})]
    scene['meshes'].append(box_mesh('other', 0.5, t=(2, 0, 0), weights={1: [(v, 1.0) for v in range(8)]}, shapes=[dict(name='grin', channel='grin', deltas={2: (0.1, 0.1, 0.1), 5: (0, 0, 0.4)})]))
    out['morph_meshes'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.05, 0), 1: (0.01, 0, 0), 2: (0, 0.0, 0.3)})]
    out['morph_tiny'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 1: (0, 0.5, 0)}), dict(name='shy', channel='shy', deltas={1: (0.5, 0, 0), 2: (0.1, 0.2, 0.3)})]
    out['morph_shared'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.05, 0)})]
    out['morph_only_tiny'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(60, 1.0, 1.0, 2))
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={v: (0, 0.5, 0.1 * (v % 3)) for v in range(0, 110)})]
    out['morph_many'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(60, 1.0, 1.0, 2))
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={v: (0, 0.5, 0.1 * (v % 3)) for v in range(0, 40)})]
    out['morph_forty'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(300, 1.0, 1.0, 2))
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={v: (0, 0.5, 0.1 * (v % 3)) for v in range(0, 240, 2)})]
    out['morph_split'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)})]
    scene['meshes'][0]['geometry'] = 'data_body'
    out['morph_geoname'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)})]
    scene['meshes'].insert(0, box_mesh('rigid', 0.5, t=(2, 0, 0), weights={1: [(v, 1.0) for v in range(8)]}))
    scene['meshes'].append(box_mesh('last', 0.5, t=(-2, 0, 0), weights={1: [(v, 1.0) for v in range(8)]}))
    out['morph_middle'] = scene
    anim = {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}, 'frown': {'D': [(0, 100.0), (1, 25.0)]}}}
    scene = strip_scene(chain(2), anim)
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0.3, 0.3, 0.3), 2: (0.2, 0.25, 0.1)})]
    out['morph_component'] = scene
    scene = strip_scene(chain(2), anim)
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0, 0.5, 0, 0), 2: (0.2, 0, 0, 0, 3.0, 0), 4: (0.4, 0, 0, -1, -1, -1)})]
    out['morph_normals'] = scene
    scene = strip_scene(chain(2), anim)
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0.2), 3: (0.2, 0.1, 0)})]
    scene['meshes'][0].update(t=(1, 2, 3), r=(20, 30, 40), s=(2, 2, 2))
    out['morph_node'] = scene
    scene = strip_scene(chain(2), anim)
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0.2)})]
    scene['meshes'][0].update(parent=1, t=(0, 0.5, 0), r=(0, 0, 30))
    out['morph_under_bone'] = scene
    scene = strip_scene(chain(2), anim)
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 5: (0.1, 0.2, 0.3)}), dict(name='frown', channel='frown', deltas={2: (0.4, 0, 0), 3: (0, 0.3, 0)})]
    out['morph_sets'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(400, 1.0, 1.0, 2))
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={v: (0, 0.5, 0.1 * (v % 3)) for v in range(400, 520, 2)})]
    out['morph_middle_region'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(400, 1.0, 1.0, 2))
    scene['meshes'][0]['materials'] = [r % 2 for r in range(400)]
    scene['materials'] = ['one', 'two']
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={v: (0, 0.5, 0.1) for v in range(0, 40)})]
    out['morph_materials'] = scene
    scene = strip_scene(chain(2), anim)
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 3: (0.2, 0, 0)})]
    scene['meshes'][0]['normals'] = None
    scene['meshes'][0].pop('normals')
    out['morph_no_normals'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0.25, 0.0), (0.5, 100.0), (1.5, 20.0)]}, 'frown': {'D': [(0.5, 10.0), (2, 90.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)}), dict(name='frown', channel='frown', deltas={3: (0.3, 0, 0)})]
    out['morph_keys'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'] = [box_mesh('cubea', 0.5, t=(2, 0, 0), shapes=[dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)})]), box_mesh('cubeb', 0.5, t=(-2, 0, 0))]
    out['morph_joined'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}, 'grin': {'D': [(0, 100.0), (1, 0.0)]}}})
    scene['meshes'] = [box_mesh('cubea', 0.5, t=(2, 0, 0), shapes=[dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0)})]), box_mesh('cubeb', 0.5, t=(-2, 0, 0), shapes=[dict(name='grin', channel='grin', deltas={1: (0, 0.5, 0)})])]
    out['morph_joined_both'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0]['shapes'] = [dict(name='half', channel='smile', deltas={0: (0, 0.25, 0)}, percent=50.0), dict(name='full', channel='smile', deltas={0: (0, 0.5, 0), 3: (0.2, 0, 0)})]
    out['morph_inbetween'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    scene['meshes'][0]['polygons'] = scene['meshes'][0]['polygons'] + [[0, 2]]
    scene['meshes'][0].pop('normals'); scene['meshes'][0].pop('uvs')
    out['prim_line'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    scene['meshes'][0]['polygons'] = scene['meshes'][0]['polygons'] + [[1]]
    scene['meshes'][0].pop('normals'); scene['meshes'][0].pop('uvs')
    out['prim_point'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    scene['meshes'].append(dict(name='wire', parent=None, positions=[(0, 0, 0), (1, 0, 0), (1, 1, 0)], polygons=[[0, 1], [1, 2]]))
    out['prim_only_lines'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['meshes'][0]['polygons'] = scene['meshes'][0]['polygons'] + [[0, 2], [5], [1, 3]]
    scene['meshes'][0].pop('normals'); scene['meshes'][0].pop('uvs')
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 3: (0.2, 0, 0)})]
    out['prim_mixed_shapes'] = scene
    for count in (126, 127, 128, 129):
        scene = strip_scene([dict(name='bone_%03d' % i, parent=i - 1 if i else None, t=(0, 0.5, 0)) for i in range(count)], {'idle': {'bone_003': {'R': spin(2, 20)}}})
        out['bones_%d' % count] = scene
    scene = strip_scene(chain(2), {'run': {'b1': {'R': spin(2, 10)}}, 'idle': {'b1': {'R': spin(1, 20)}}, 'walk': {'b1': {'R': spin(0, 30)}}, 'jump': {'b1': {'R': spin(2, 50)}}})
    scene['json'] = ', "editor": {"animationmapping": {"idle": 7, "walk": 0, "nothere": 3}}'
    out['mapping'] = scene
    for tag, extra in (('map_real', '"animationmapping": {"idle": 7.5}'), ('map_str', '"animationmapping": {"idle": "7"}'), ('map_first', '"animationmapping": {"run": 5}'),
                       ('clips', '"clips": [{"id": 5, "name": "cut", "animation": "idle", "start": 0, "end": 10}]'), ('extra', '"additionalfiles": []')):
        scene = strip_scene(chain(2), {'run': {'b1': {'R': spin(2, 10)}}, 'idle': {'b1': {'R': spin(1, 20)}}})
        scene['json'] = ', "editor": {' + extra + '}'
        out['j_' + tag] = scene
    for tag, extra in (('clip_cut', '"clips": [{"id": 5, "name": "cut", "animation": "idle", "start": 4, "end": 12}]'),
                       ('clip_offset', '"clips": [{"id": 5, "name": "cut", "animation": "idle", "start": 4, "end": 12, "frameoffset": 3}]'),
                       ('clip_two', '"clips": [{"id": 5, "name": "a", "animation": "idle", "start": 0, "end": 6}, {"id": 6, "name": "b", "animation": "run", "start": 10, "end": 30}]'),
                       ('clip_edge', '"clips": [{"id": 5, "name": "a", "animation": "idle", "start": 20, "end": 99}, {"id": 6, "name": "b", "animation": "idle", "start": 9, "end": 3}, {"id": 7, "name": "c", "animation": "nothere", "start": 0, "end": 3}, {"id": 8.0, "name": "d", "animation": "run", "start": -4, "end": 6.9, "frameoffset": 40}, {"id": 9, "name": "e", "animation": "run", "start": 2}]'),
                       ('clip_root', '"clips": [{"id": 5, "name": "cut", "animation": "idle", "start": 4, "end": 12, "rootmotion": "b2", "motionflags": 4294967295}, {"id": 6, "name": "x", "animation": "run", "start": 1, "end": 5, "rootmotion": "nobone", "motionflags": 4096}]'),
                       ('clip_flags_ok', '"clips": [' + ', '.join('{"id": %d, "name": "f%d", "animation": "idle", "start": 1, "end": 5, "rootmotion": "b2", "motionflags": %s}' % (i + 5, i, v) for i, v in enumerate(['2048', '4294967295', '2048.0', '"2048"', 'true', '8192', '32768', '-4294967296'])) + ']'),
                       ('clip_flags', '"clips": [' + ', '.join('{"id": %d, "name": "f%d", "animation": "idle", "start": 1, "end": 5, "rootmotion": "b2", "motionflags": %s}' % (i + 5, i, v) for i, v in enumerate(['2048', '65536', '131071', '4294967295', '2147483647', '-1', '2048.0', '"2048"', '1e5', 'true'])) + ']'),
                       ('clip_loop', '"clips": [{"id": 5, "name": "cut", "animation": "idle", "start": 4, "end": 12, "matchloop": true}]')):
        scene = strip_scene(chain(3), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}, 'idle': {'b1': {'R': spin(1, 20, 5, 1.0)}, 'b2': {'T': [(0, 0, 1, 0), (1, 1, 1, 0)]}}})
        scene['json'] = ', "editor": {' + extra + '}'
        out[tag] = scene
    for tag, extra in (('loop_root', '"clips": [{"id": 5, "name": "cut", "animation": "idle", "start": 3, "end": 17, "matchloop": true, "rootmotion": "b2"}]'),
                       ('loop_many', '"clips": [{"id": 5, "name": "a", "animation": "idle", "start": 0, "end": 24, "matchloop": true}, {"id": 6, "name": "b", "animation": "run", "start": 5, "end": 6, "matchloop": true, "frameoffset": 9}, {"id": 7, "name": "c", "animation": "run", "start": 8, "end": 8, "matchloop": true}]')):
        scene = strip_scene(chain(3), {'run': {'b1': {'R': spin(0, 70, 3, 1.0), 'S': [(0, 1, 1, 1), (1, 1.5, 2, 0.5)]}}, 'idle': {'b1': {'R': spin(1, 120, 5, 1.0), 'T': [(0, 0.2, 0, 0), (1, 0, 1, 0.5)]}, 'b2': {'R': spin(2, -50, 4, 1.0), 'T': [(0, 0, 1, 0), (1, 1, 1, 0)], 'S': [(0, 1, 1, 1), (1, 0.5, 1.5, 1)]}}})
        scene['json'] = ', "editor": {' + extra + '}'
        out[tag] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (0.5, 80.0), (1, 30.0)]}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(300, 1.0, 1.0, 2))
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={v: (0, 0.5, 0.1 * (v % 3)) for v in range(0, 240, 2)})]
    scene['json'] = ', "editor": {"clips": [{"id": 5, "name": "cut", "animation": "wave", "start": 2, "end": 20, "matchloop": true}]}'
    out['loop_morph'] = scene
    scene = dict(scene, json=scene['json'].replace('20', '99'))
    out['loop_morph_end'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': [(0, 0, 0, 80.0), (0.2, 0, 0, 5.0), (1, 0, 0, 0.0)]}}})
    scene['json'] = ', "editor": {"clips": [{"id": 5, "name": "cut", "animation": "wave", "start": 8, "end": 99}, {"id": 6, "name": "late", "animation": "wave", "start": 98, "end": 99}]}'
    out['clip_end'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40)}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(35000, 0.01, 1.0, 2))
    out['wide'] = scene
    for tag, extra in (('att', '"attachments": [{"name": "hand", "bone": "b2", "transform": "1 0 0 0 0 1 0 0 0 0 1 0 5 6 7 1"}, {"name": "far", "bone": "nobone", "transform": "1 2"}, {"name": "short", "bone": "b1", "transform": "1 2 3"}, {"name": "num", "bone": "b1", "transform": 5}, {"name": "spaced", "bone": "b1", "transform": "  2.5   0 0 0 0 2.5 0 0 0 0 2.5 0 1e1 -3 0.5 1  "}]'),
                       ('ev', '"events": [{"name": "step", "frame": 6, "clip": 2}, {"name": "anim", "frame": 3, "animation": "idle"}, {"name": "both", "frame": 5, "animation": "run", "clip": 1}, {"name": "nonum", "frame": "x", "clip": 1}, {"name": "neg", "frame": -4, "clip": 1}, {"name": 7, "frame": 1, "clip": 1}, {"name": "late", "frame": 1000, "clip": 2}, {"name": "real", "frame": 2.7, "clip": 2}]'),
                       ):
        scene = strip_scene(chain(3), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}, 'idle': {'b1': {'R': spin(1, 20, 5, 1.0)}}})
        scene['json'] = ', "editor": {' + extra + '}'
        out[tag] = scene
    for tag, extra in (                       ('con_b', '"constraints": [{"bone": "zz", "config": {}}, {"bone": "b1", "config": 5}]'),
                                              ('con_d', '"constraints": [{"bone": "b1", "config": {"a": "\u00fc"}}]'),
                       ('ev_type', '"events": [{"name": "a", "frame": 1, "clip": 1, "type": 1}, {"name": "", "frame": 2, "clip": 1, "type": 1}, {"name": "b", "frame": 3, "clip": 1, "type": 2}, {"name": "c", "frame": 4, "clip": 1, "type": 0}, {"name": "d", "frame": 5, "clip": 1, "type": 1.0}, {"name": "e", "frame": 6, "clip": 1, "type": -1}, {"name": "f", "frame": 7, "clip": 1, "type": true}, {"name": "g", "frame": 8, "clip": 1, "type": null}, {"name": "h", "frame": 9, "clip": 1, "type": "1"}, {"name": "i", "frame": 10, "clip": 1, "type": 0.5}, {"name": "", "frame": 11, "clip": 1}]'),
                       ('ev_names', '"events": [{"name": "r", "frame": 1, "animation": "run"}, {"name": "i", "frame": 2, "animation": "idle"}, {"name": "w", "frame": 3, "animation": "walk"}, {"name": "z", "frame": 4, "animation": "zzz"}, {"name": "e", "frame": 5, "animation": ""}, {"name": "c", "frame": 6, "clip": 0, "animation": "idle"}, {"name": "s", "frame": 7, "clip": "x", "animation": "walk"}]')):
        scene = strip_scene(chain(3), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}, 'idle': {'b1': {'R': spin(1, 20, 5, 1.0)}}, 'walk': {'b1': {'R': spin(0, 20, 5, 1.0)}}})
        scene['json'] = ', "editor": {' + extra + '}'
        out[tag] = scene
    for tag, bones, extra in (('con_chain', 4, '"constraints": [{"bone": "b1", "config": {"a": "0 1 0", "s": 50, "ge": true, "m": 20.5}}, {"bone": "b2", "config": {"ts": 17.7, "t": true}}, {"bone": "b3", "config": {"a": "1 1 0", "lamin": "0 0 -0.7853981633974483", "lamax": "0 0 0.5", "rax": true, "ray": false, "raz": true, "tm": -4}}, {"bone": "b0", "config": {"a": "0 0 1", "tm": "x"}}]'),
                              ('con_tree', 5, '"constraints": [{"bone": "b1", "config": {"a": "0.5 0.2 -1"}}, {"bone": "b2", "config": {"s": 7}}, {"bone": "b4", "config": {"a": "", "tm": 3.5}}]')):
        scene = strip_scene(chain(bones), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}})
        if tag == 'con_tree':
            scene['bones'][3]['parent'] = 1
            scene['bones'][4]['t'] = (0.3, 0.5, 0.2)
        scene['json'] = ', "editor": {' + extra + '}'
        out[tag] = scene
    # WE 2.9's tail fallbacks: a leaf whose skinned vertices sit around it (box), bones without skinned vertices
    # (parent offset, then 1), a negative `s`
    scene = strip_scene(chain(2), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(2, 1.0, 1.0, 2), t=(0, -2, 0))
    scene['json'] = ', "editor": {"constraints": [{"bone": "b1", "config": {}}, {"bone": "b0", "config": {"s": -3, "a": "0 0 1"}}]}'
    out['con_box'] = scene
    scene = strip_scene(chain(4), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}})
    scene['meshes'][0].update(skel_fbx.quad_strip(2, 1.0, 1.0, 2))
    scene['meshes'][0]['clusters'] = {
        0: ([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1], [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]),
        1: ([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1], [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 1]),
    }
    scene['json'] = ', "editor": {"constraints": [{"bone": "b3", "config": {}}, {"bone": "b2", "config": {"a": "0 1 0"}}, {"bone": "b1", "config": {"s": -1}}]}'
    out['con_leaf'] = scene
    def face(anims):
        face_scene = strip_scene(chain(2), anims)
        face_scene['meshes'][0].update(skel_fbx.quad_strip(300, 1.0, 1.0, 2))
        face_scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={v: (0, 0.5, 0.1 * (v % 3)) for v in range(0, 240, 2)})]
        return face_scene
    out['onekey_morph'] = face({'pose': {'b1': {'R': [(0, 0, 0, 40)]}, 'smile': {'D': [(0, 60.0)]}}})
    out['onekey_morph_zero'] = face({'pose': {'b1': {'R': [(0, 0, 0, 40)]}, 'smile': {'D': [(0, 0.0)]}}})
    scene = strip_scene(chain(3), {'pose': {'b1': {'R': [(0, 0, 0, 40)]}}, 'wave': {'b1': {'R': spin(2, 40)}}})
    scene['json'] = ', "editor": {"clips": [{"id": 5, "name": "cut", "animation": "pose", "start": 0, "end": 5}, {"id": 6, "name": "still", "animation": "pose", "start": 0, "end": 0, "matchloop": true}], "events": [{"name": "e", "frame": 3, "animation": "pose"}]}'
    out['onekey_cut'] = scene
    for tag, offset in (('below', '-3'), ('real', '2.7'), ('text', '"4"')):
        scene = strip_scene(chain(3), {'wave': {'b1': {'R': spin(2, 40)}}})
        scene['json'] = ', "editor": {"clips": [{"id": 5, "name": "cut", "animation": "wave", "start": 2, "end": 9, "frameoffset": %s}]}' % offset
        out['frameoffset_' + tag] = scene
    scene = face({'wave': {'b1': {'R': spin(2, 40)}, 'smile': {'D': [(0, 0.0), (1, 100.0)]}}})
    scene['extras'] = {'extra.fbx': face({'grin': {'b1': {'R': spin(1, 30)}, 'smile': {'D': [(0, 10.0), (0.5, 90.0), (1, 40.0)]}}})}
    scene['json'] = ', "editor": {"additionalfiles": ["models/{name}/extra.fbx"]}'
    out['additional_morph'] = scene
    scene = strip_scene(chain(3), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}})
    scene['extras'] = {'extra.fbx': strip_scene(chain(3), {'jump': {'b1': {'R': spin(1, 40, 3, 1.0)}}, 'idle': {'b2': {'T': [(0, 0, 1, 0), (1, 1, 1, 0)]}}})}
    scene['json'] = ', "editor": {"additionalfiles": ["models/{name}/extra.fbx"]}'
    out['additional'] = scene
    scene = strip_scene(chain(3), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}})
    scene['extras'] = {'extra.fbx': strip_scene(chain(3), {'jump': {'b1': {'R': spin(1, 40, 3, 1.0)}}})}
    scene['json'] = ', "editor": {"additionalfiles": ["extra.fbx", "models/{name}/missing.fbx", "models/{name}/extra.fbx"], "animationmapping": {"jump": 9}}'
    out['additional_paths'] = scene
    scene = strip_scene(chain(3), {'run': {'b1': {'R': spin(2, 10, 3, 1.0)}}})
    scene['extras'] = {'extra.fbx': strip_scene(chain(4), {'jump': {'b3': {'R': spin(1, 40, 3, 1.0)}, 'b1': {'T': [(0, 0, 1, 0), (2, 1, 1, 0)]}}})}
    scene['json'] = ', "editor": {"additionalfiles": ["models/{name}/extra.fbx"]}'
    out['additional_other'] = scene
    scene = strip_scene(chain(3), {'wave': {'b1': {'R': spin(2, 40)}}})
    scene['bones'][1].update(rotpiv=(0.3, 0.2, 0.1), scaoff=(0.1, 0, 0.2))
    out['pivot_anim'] = scene
    scene = strip_scene(chain(3), {'wave': {'b2': {'R': spin(2, 40), 'T': [(0, 0, 1, 0), (1, 1, 1, 0)], 'S': [(0, 1, 1, 1), (1, 2, 2, 2)]}}})
    scene['bones'][1].update(rotpiv=(0.3, 0.2, 0.1), rotoff=(0.1, 0, 0.2), scapiv=(0.4, 0, 0))
    scene['bones'][2].update(rotpiv=(0.1, 0.1, 0.1))
    out['pivot_trs'] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': spin(2, 40, 3, 2.0)}}})
    scene['bones'][1].update(rotpiv=(0.3, 0.2, 0.1))
    scene['norange'] = True
    out['pivot_norange'] = scene
    scene = strip_scene(chain(3), {'wave': {'b1': {'R': [(0.25, 0, 0, 0), (1.5, 0, 0, 40)]}, 'b2': {'T': [(0.5, 0, 1, 0), (2.0, 1, 1, 0)]}}})
    scene['norange'] = True
    out['norange'] = scene
    for tag, tangents, binormals, normals in (('tan_only', True, False, True), ('tan_both', True, True, True), ('tan_flip', True, True, True),
                                              ('tan_nonormal', True, False, False)):
        scene = strip_scene(chain(3), {'wave': {'b1': {'R': spin(2, 40)}}})
        mesh = scene['meshes'][0]
        count = len(mesh['normals'])
        mesh['tangents'] = [(0.8 + 0.01 * (i % 5), 0.1 * (i % 3), 0.2 - 0.02 * (i % 4)) for i in range(count)]
        if binormals:
            sign = -1.0 if tag == 'tan_flip' else 1.0
            mesh['binormals'] = [(0.1 * (i % 2), sign * 0.9, 0.3 * (i % 3)) for i in range(count)]
        if not normals:
            mesh['normals'] = None
        out[tag] = scene
    scene = strip_scene(chain(2), {'wave': {'b1': {'R': {1: [(i / 24, 0.05 * i * i / 4) for i in range(0, 6)], 2: [(0, 0.0), (2.0, -0.0007), (2.5, 0.0003)]}}}})
    scene['bones'][1].update(r=(-90.00001, 0, 0))
    out['axes_apart'] = scene
    path = os.path.join(HERE, 'rotation_test_curves.json')
    if os.path.exists(path):
        import json
        curves = json.load(open(path))
        per = {1: [(t / 46186158000, v) for t, v in zip(*curves['d|Y'])], 2: [(t / 46186158000, v) for t, v in zip(*curves['d|Z'])]}
        scene = strip_scene(chain(2), {'wave': {'b1': {'R': per}}})
        scene['bones'][1].update(r=(-90.00000933466734, 0, 0))
        out['rotation_test'] = scene
    return out


def random_case(seed):
    r = random.Random(seed)
    count = r.randint(2, 14)
    bones = []
    for i in range(count):
        b = dict(name='n%d_%s' % (i, r.choice(['arm', 'leg', 'hip', 'tail', 'jaw'])), parent=r.randint(0, i - 1) if i else None)
        if i:
            b['t'] = (round(r.uniform(-1, 1), 2), round(r.uniform(0, 1.5), 2), round(r.uniform(-0.5, 0.5), 2))
        if r.random() < 0.3:
            b['r'] = (round(r.uniform(-60, 60)), round(r.uniform(-60, 60)), round(r.uniform(-60, 60)))
        if r.random() < 0.15:
            b['s'] = (round(r.uniform(0.5, 2), 2),) * 3
        bones.append(b)
    stacks = {}
    for c in range(r.randint(1, 2)):
        channels = {}
        for node in r.sample([b['name'] for b in bones], r.randint(1, min(4, count))):
            tracks = {}
            times = sorted(set(round(r.uniform(0, 2), 2) for _ in range(r.randint(2, 5))) | {0.0})
            if r.random() < 0.8:
                tracks['R'] = [(t, round(r.uniform(-90, 90), 1), round(r.uniform(-90, 90), 1), round(r.uniform(-90, 90), 1)) for t in times]
            if r.random() < 0.4:
                tracks['T'] = [(t, round(r.uniform(-1, 1), 2), round(r.uniform(0, 1), 2), round(r.uniform(-1, 1), 2)) for t in times]
            if r.random() < 0.3:
                tracks['S'] = [(t, *[round(r.uniform(0.6, 1.6), 2)] * 3) for t in times]
            if tracks:
                channels[node] = tracks
        if channels:
            stacks['clip%d' % c] = channels
    if not stacks:
        stacks['clip0'] = {bones[-1]['name']: {'R': spin(2, 30)}}
    scene = strip_scene(bones, stacks, fps=r.choice([11, 6, 10, 3]))
    scene['meshes'][0]['t'] = (round(r.uniform(-1, 1), 2), 0, 0) if r.random() < 0.3 else (0, 0, 0)
    return scene


def colour_cases():
    """vertex colours of an animated file (LayerElementColor), with the option `vertexcolors` and without.
    Not here: an index past the values, the real one drops that mesh and writes a file without any, ours paints it white"""
    turn = {'wave': {'b1': {'R': spin(2, 40)}}}

    def corners(scene, mesh=0):
        return [i for polygon in scene['meshes'][mesh]['polygons'] for i in polygon]

    def ramp(n):
        return [(round(k / n, 3), round(1 - k / n, 3), 0.25, 1.0) for k in range(n)]

    def by_point(scene, mesh=0):
        return [(p % 2, 0.5, round(p / 9, 3), 1.0) for p in corners(scene, mesh)]

    out = {}
    for name, make in {
        'point': lambda s: [{'values': by_point(s)}],
        'corner': lambda s: [{'values': ramp(len(corners(s)))}],
        'clamp': lambda s: [{'values': [((-0.2, 1.5, 0.999, 0.5), (0.2, 0.7, 1 / 3, 1.2))[k % 2] for k in corners(s)]}],
        'unset': lambda s: [{'values': by_point(s), 'index': [-1 if k % 5 == 2 else k for k in range(len(corners(s)))]}],
        'same': lambda s: [{'values': [(1, 0, 0, 1)], 'index': [0] * len(corners(s))}],
        'second': lambda s: [{'values': by_point(s)}, {'values': ramp(len(corners(s)))}],
    }.items():
        for option in ('on', 'off'):
            scene = strip_scene(chain(3), turn)
            scene['meshes'][0]['colors'] = make(scene)
            out['colour_%s_%s' % (name, option)] = scene
    # colours on one mesh only: two rigid meshes of one node and material are merged when their layouts agree
    for which in ('both', 'one', 'sets'):
        scene = strip_scene(chain(2), turn)
        scene['meshes'].append(box_mesh('left', 0.5, parent=1, t=(0, 0.5, 0)))
        scene['meshes'].append(box_mesh('right', 0.4, parent=1, t=(0, 0.5, 0)))
        scene['meshes'][1]['colors'] = [{'values': by_point(scene, 1)}]
        if which != 'one':
            scene['meshes'][2]['colors'] = [{'values': by_point(scene, 2)}] * (2 if which == 'sets' else 1)
        out['colour_meshes_%s_on' % which] = scene
    scene = strip_scene(chain(2), turn)
    scene['meshes'][0]['shapes'] = [dict(name='smile', channel='smile', deltas={0: (0, 0.5, 0), 3: (0.2, 0, 0)})]
    scene['meshes'][0]['colors'] = [{'values': ramp(len(corners(scene)))}]
    out['colour_shape_on'] = scene
    scene = strip_scene(chain(2), turn, materials=['red', 'blue'])
    scene['meshes'][0]['materials'] = [k % 2 for k in range(len(scene['meshes'][0]['polygons']))]
    scene['meshes'][0]['colors'] = [{'values': by_point(scene)}]
    out['colour_materials_on'] = scene
    scene = strip_scene(chain(2), turn)
    scene['noskin'] = True
    scene['meshes'][0]['colors'] = [{'values': by_point(scene)}]
    out['colour_noskin_on'] = scene
    for name, scene in out.items():
        if name.endswith('_on'):
            scene['json'] = scene.get('json', '') + ', "vertexcolors": true'
    return out


def odd_cases():
    """files with a broken or doubled part: what the converter drops, and what it goes on with. Not in here: a curve without any key costs the
    original the whole file (ours leaves the curve out), and with a bad index in one of two shapes it writes the same two in the other order"""
    def records(tree, kind, sub=None):
        return [n for n in tree[2].children if n.name == kind and (sub is None or n.props[2] == sub)]

    def child(node, name):
        return next(c for c in node.children if c.name == name)

    def anywhere(node, name):
        return [node] * (node.name == name) + [f for c in node.children for f in anywhere(c, name)]

    def rig(**extra):
        return strip_scene(chain(3), {'wave': {'b1': {'R': spin(2, 40)}, 'b2': {'T': [(0, 0, 1, 0), (1, 1, 1, 0)]}}}, **extra)

    def two_materials(numbers):
        def edit(tree):
            mesh, second = records(tree, 'Model', 'Mesh')[0], records(tree, 'Material')[1]
            tree[3].children.append(skel_fbx.connect('OO', second.props[0][1], mesh.props[0][1]))
            anywhere(records(tree, 'Geometry', 'Mesh')[0], 'Materials')[0].props = [('i', numbers)]
        return rig(materials=['one', 'two'], edit=edit)

    def two_skins(tree):
        skin, clusters = records(tree, 'Deformer', 'Skin')[0], records(tree, 'Deformer', 'Cluster')
        geometry, bones = records(tree, 'Geometry', 'Mesh')[0], records(tree, 'Model', 'LimbNode')
        other = copy.deepcopy(skin)
        other.props[0] = skel_fbx.L(9000)
        tree[2].children.append(other)
        tree[3].children.append(skel_fbx.connect('OO', 9000, geometry.props[0][1]))
        for i, cluster in enumerate(clusters):
            turned = copy.deepcopy(cluster)
            turned.props[0] = skel_fbx.L(9001 + i)
            tree[2].children.append(turned)
            tree[3].children.append(skel_fbx.connect('OO', 9001 + i, 9000))
            tree[3].children.append(skel_fbx.connect('OO', bones[len(bones) - 1 - i].props[0][1], 9001 + i))

    def no_bone(tree):
        cluster = records(tree, 'Deformer', 'Cluster')[1].props[0]
        tree[3].children = [c for c in tree[3].children if not (c.props[2] == cluster)]

    def far_weight(tree):
        child(records(tree, 'Deformer', 'Cluster')[1], 'Indexes').props[0][1][0] = 5000

    def far_shape(tree):
        child(records(tree, 'Geometry', 'Shape')[0], 'Indexes').props[0][1][-1] = 5000

    def no_shape_normals(tree):
        shape = records(tree, 'Geometry', 'Shape')[0]
        shape.children = [c for c in shape.children if c.name != 'Normals']

    def curve(times, values):
        def edit(tree):
            first = records(tree, 'AnimationCurve')[2]
            child(first, 'KeyTime').props = [('l', [round(t * skel_fbx.KTIME) for t in times])]
            child(first, 'KeyValueFloat').props = [('f', [float(v) for v in values])]
        return edit

    def shapes(edit, names=('open', 'shut')):
        scene = rig(edit=edit)
        scene['meshes'][0]['shapes'] = [dict(name=n, channel=n, deltas={v: (0.2 * k, 0, 0.1, 0, 0, 0) for v in (1, 2, 3)}) for k, n in enumerate(names, 1)]
        return scene

    def flat_mesh():
        scene = rig()
        helper = copy.deepcopy(scene['meshes'][0])
        helper.update(name='helper', positions=[(0.0, 0.0, 0.0)] * len(helper['positions']))
        scene['meshes'].insert(0, helper)
        return scene

    def frames(tangent, binormal):
        scene = rig()
        mesh = scene['meshes'][0]
        corners = sum(len(p) for p in mesh['polygons'])
        # different on every corner where nothing is asked for
        turned = [(math.cos(c * 0.3), math.sin(c * 0.3), 0.0) for c in range(corners)]
        mesh['tangents'] = [tangent] * corners if tangent else turned
        mesh['binormals'] = [binormal] * corners if binormal else turned
        return scene

    return {'odd_material': two_materials([1]), 'odd_materials': two_materials([1, 1]), 'odd_skins': rig(edit=two_skins), 'odd_nobone': rig(edit=no_bone),
            'odd_farweight': rig(edit=far_weight), 'odd_farshape': shapes(far_shape, ('open',)), 'odd_shapenormals': shapes(no_shape_normals),
            'odd_uneven': rig(edit=curve([0, 0.5, 1], [0, 40])), 'odd_sametime': rig(edit=curve([0, 0.5, 0.5], [0, 180, 0])),
            'odd_flatmesh': flat_mesh(), 'odd_notangent': frames((0, 0, 0), (0, 0, 0)), 'odd_sametangent': frames((1, 0, 0), None),
            'odd_samebinormal': frames(None, (0, 1, 0)), 'odd_owntangents': frames(None, None)}


def similar(a, b, tolerance=2e-6):
    """the same dump apart from float digits: every number within a relative `tolerance` (or 1e-6 absolute)"""
    if len(a) != len(b):
        return False
    for x, y in zip(a, b):
        if x == y:
            continue
        tx, ty = x.split(), y.split()
        if len(tx) != len(ty):
            return False
        for u, v in zip(tx, ty):
            if u == v:
                continue
            try:
                fu, fv = float(u), float(v)
            except ValueError:
                return False
            if abs(fu - fv) > max(1e-6, tolerance * max(abs(fu), abs(fv))):
                return False
    return True


def run(work, name, scene, out=sys.stdout):
    folder = os.path.join(work, 'models', name)
    os.makedirs(folder, exist_ok=True)
    fbx = os.path.join(folder, name + '.fbx')
    noskin = scene.pop('noskin', False)
    open(fbx, 'wb').write(skel_fbx.build(scene, binary=not os.environ.get('SKEL_ASCII')))
    for extra_name, extra_scene in scene.pop('extras', {}).items():
        open(os.path.join(folder, extra_name), 'wb').write(skel_fbx.build(extra_scene, binary=not os.environ.get('SKEL_ASCII')))
    open(os.path.join(folder, name + '.json'), 'w').write('{"normals": true, "tangentspace": true%s%s}' % ('' if noskin else ', "skinning": true', scene.get('json', '').replace('{name}', name)))
    real = os.path.join(work, name + '.real.mdl')
    mine = os.path.join(work, name + '.mine.mdl')
    for path in (real, mine):
        if os.path.exists(path):
            os.unlink(path)
    subprocess.run([COMPILE, 'mdl', fbx, real], capture_output=True, env=ENV, timeout=180)
    result = subprocess.run([TOOL, 'skelmdl', fbx, mine, 'materials/models/' + name] + (['noskin'] if noskin else []), capture_output=True, text=True)
    if not os.path.exists(real):
        # a refusal of ours ends with 1, anything else is a crash
        if not os.path.exists(mine) and result.returncode == 1:
            print('%-14s both refuse' % name, file=out)
            return True
        print('%-14s the real compiler wrote nothing, ours ended with %d' % (name, result.returncode), file=out)
        return False
    if not os.path.exists(mine):
        print('%-14s ours failed: %s' % (name, result.stderr.strip()[:200]), file=out)
        return False
    same = open(real, 'rb').read() == open(mine, 'rb').read()
    close = same
    if not same:
        a = subprocess.run([sys.executable, DUMP, real], capture_output=True, text=True).stdout.splitlines()
        b = subprocess.run([sys.executable, DUMP, mine], capture_output=True, text=True).stdout.splitlines()
        close = similar(a, b)
    print('%-14s %s' % (name, 'identical' if same else ('float noise only (last bits of sin / cos)' if close else 'DIFFERS')), file=out)
    if not same and not close:
        diff = subprocess.run([sys.executable, DUMP, real, mine], capture_output=True, text=True).stdout.splitlines()
        for line in diff[:int(os.environ.get('DIFF_LINES', '14'))]:
            print('    ' + line[:200], file=out)
        scene_diff = subprocess.run([SCENE, fbx], capture_output=True, text=True, env=ENV).stdout.splitlines()
        print('    scene: ' + (scene_diff[0] if scene_diff else '?'), file=out)
        for line in scene_diff[1:8]:
            print('      ' + line[:160], file=out)
    return close


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_skel')
    wanted = sys.argv[2:]
    os.makedirs(work, exist_ok=True)
    table = {**cases(), **colour_cases(), **odd_cases()}
    table = {name: scene for name, scene in table.items() if not wanted or name in wanted or name.split('_')[0] + '_*' in wanted}
    table.update({w: random_case(int(w[6:])) for w in wanted if w.startswith('random')})

    def quiet(item):
        text = io.StringIO()
        return run(work, *item, out=text), text.getvalue()

    ok = 0
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        for same, text in pool.map(quiet, table.items()):
            ok += same
            print(text, end='', flush=True)
    print('%d of %d identical' % (ok, len(table)))


if __name__ == '__main__':
    main()

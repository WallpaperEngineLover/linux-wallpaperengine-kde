#!/usr/bin/env python3
"""Path choices in the layer properties, WE's editor against ours: which place, scale, angles and path values a layer
has after "Follow path" / "Path deformation" get another path, or the layer another parent or bone attachment.

    path_choices.py make <dir>                       the projects pathrules2d, pathrules3d, bonepoint and boneclip for
                                                     WE's editor (bonepoint: the puppet of workshop item 3641773698,
                                                     boneclip: the same with a clip that holds another pose)
    path_choices.py compare <dir> <we scenes> <work dir>

In WE's editor the choices of each run in CHOICES are made by hand in turn from the project as `make` wrote it, the
project saved after each and its scene.json copied to <we scenes>/<name>.json. `compare` makes the same choices with `lwe-editor --path-case`; scenes that are not there are
skipped, and each scene has to differ from the one before (else the comparison shows nothing).
"""
import json
import math
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
EDITOR = os.environ.get('LWE_EDITOR', HERE + '/../../../build/output/lwe-editor')
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
P1, P2, FOLLOWER, BENT, CHILD = 70, 71, 100, 101, 102
# bone 0 and 1 of the clip: moved by x y, turned by z
POSE = [((30, 60), 0.4), ((-20, 15), -0.7)]
CHOICES = [
    ('pathrules2d', [
        ('a1', FOLLOWER, 'pathsource', P1), ('a2', FOLLOWER, 'pathsource', P2), ('a3', FOLLOWER, 'pathsource', None),
        ('b1', BENT, 'pathdeformsource', P1), ('b2', BENT, 'pathdeformsource', P2),
        ('b3', BENT, 'pathdeformsource', None),
        ('c1', CHILD, 'pathfollow', True), ('c2', CHILD, 'pathfollow', False),
    ]),
    ('pathrules3d', [
        ('d1', BENT, 'pathdeformsource', P1), ('d2', BENT, 'pathdeformsource', P2),
        ('d3', BENT, 'pathdeformsource', None),
    ]),
    ('pathrules3d', [
        ('e1', FOLLOWER, 'pathsource', P1), ('e2', FOLLOWER, 'pathsource', P2), ('e3', FOLLOWER, 'pathsource', None),
        ('f1', CHILD, 'pathfollow', True), ('f2', CHILD, 'pathfollow', False),
        ('g1', CHILD, 'parent', None), ('g2', CHILD, 'parent', BENT), ('g3', CHILD, 'parent', None),
        ('g4', FOLLOWER, 'parent', P2), ('g5', FOLLOWER, 'parent', None),
    ]),
    ('bonepoint', [
        ('h1', CHILD, 'attachment', None), ('h2', CHILD, 'attachment', 'hand'), ('h3', CHILD, 'attachment', None),
    ]),
    ('bonepoint', [('i1', CHILD, 'parent', None)]),
    ('boneclip', [
        ('j1', CHILD, 'attachment', None), ('j2', CHILD, 'attachment', 'hand'), ('j3', CHILD, 'attachment', None),
    ]),
    ('boneclip', [('k1', CHILD, 'parent', None)]),
]

def make(out):
    sys.path.insert(0, HERE)
    import path_follow
    for name in ('pathrules2d', 'pathrules3d'):
        folder = out + '/' + name
        shutil.rmtree(folder, ignore_errors=True)
        path_follow.make(folder)
        scene = json.load(open(folder + '/scene.json'))
        size = 0.002 if name.endswith('3d') else 1

        def text(x, y, z=0):
            return '%g %g %g' % (x * size, y * size, z * size)

        def scale(x, y):
            return '%g %g 1' % ((x * 0.01, y * 0.01) if size != 1 else (x, y))

        paths = [o for o in scene['objects'] if 'path' in o]
        paths[0].update(name='P1', origin=text(100, 50), angles='0 0 0.3', scale='1.5 1 1')
        paths[1].update(name='P2')
        paths[2].update(name='P3', parent=FOLLOWER)
        for path in paths:
            for point in path['path']['points']:
                for key in ('position', 'incoming', 'outgoing'):
                    if key in point:
                        point[key] = text(*map(float, point[key].split()))
        tile = next(o for o in scene['objects'] if o['id'] == FOLLOWER)
        tile = {k: v for k, v in tile.items() if not k.startswith('path')}
        layers = [
            dict(tile, id=FOLLOWER, name='A_follow', origin=text(300, 200), angles='0 0 0.4', scale=scale(2, 0.5),
                 pathprogress=0.3, pathalign=True),
            dict(tile, id=BENT, name='B_bend', origin=text(400, 300), angles='0 0 0.4', scale=scale(2, 0.5)),
            dict(tile, id=CHILD, name='C_child', parent=P1, origin=text(50, 60), angles='0 0 0.2', scale=scale(1, 1),
                 pathprogress=0.5),
        ]
        scene['objects'] = paths + layers
        if size != 1:
            scene['general'].update(orthogonalprojection=None, fov=50)
            scene['camera'] = {'eye': '0 0 3', 'center': '0 0 0', 'up': '0 1 0'}
        json.dump(scene, open(folder + '/scene.json', 'w'), indent=1)
    shutil.rmtree(out + '/bonepoint', ignore_errors=True)
    bone_point(out + '/bonepoint')
    shutil.rmtree(out + '/boneclip', ignore_errors=True)
    bone_point(out + '/boneclip', clip=True)


def bone_point(folder, clip=False):
    import path_follow
    import puppet_pose
    path_follow.make(folder)
    follow = json.load(open(folder + '/scene.json'))
    puppet_pose.make(folder + '/puppet', [0])
    for kind in ('models', 'materials'):
        shutil.copytree('%s/puppet/%s' % (folder, kind), '%s/%s' % (folder, kind), dirs_exist_ok=True)
    puppet = json.load(open(folder + '/puppet/scene.json'))['objects'][0]
    shutil.rmtree(folder + '/puppet')
    puppet = {k: v for k, v in puppet.items() if k not in ('alpha', 'locktransforms') and (clip or k != 'animationlayers')}
    tile = next(o for o in follow['objects'] if o['id'] == FOLLOWER)
    tile = {k: v for k, v in tile.items() if not k.startswith('path')}
    follow['objects'] = [
        dict(puppet, id=P1, name='Puppet', origin='900 500 0', angles='0 0 0.3', scale='0.6 0.4 1'),
        dict(tile, id=CHILD, name='C_child', parent=P1, attachment='hand', origin='50 60 0', angles='0 0 0.2', scale='2 0.5 1'),
    ]
    json.dump(follow, open(folder + '/scene.json', 'w'), indent=1)

    model = '%s/%s' % (folder, json.load(open('%s/%s' % (folder, puppet['image'])))['puppet'])
    data = open(model, 'rb').read()
    if b'MDAT0001' in data:
        sys.exit('the puppet has attachments of its own')
    turned, away = 0.5, (40, -25, 0)
    c, s = math.cos(turned), math.sin(turned)
    entry = struct.pack('<HH', 1, 1) + b'hand\0' + struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, *away, 1)
    at = data.index(b'MDLA')
    block = b'MDAT0001\0' + struct.pack('<I', at + 13 + len(entry)) + entry
    ends = data.index(b'MDLS') + 9
    if struct.unpack_from('<I', data, ends)[0] != at:
        sys.exit('the skeleton does not end at the clips')
    clips = at + 9
    end = struct.unpack_from('<I', data, clips)[0] + len(block)
    data = data[:at] + block + data[at:clips] + struct.pack('<I', end) + data[clips + 4:]
    open(model, 'wb').write(hold_pose(data) if clip else data)


def hold_pose(data):
    """every key of the clip the same, so that the moment of the click does not matter"""
    data = bytearray(data)
    at = data.index(b'loop\0', data.index(b'MDLA')) + 5
    _, _, _, bones = struct.unpack_from('<fIII', data, at)
    at += 16
    for bone in range(bones):
        _, size = struct.unpack_from('<II', data, at)
        at += 8
        key = list(struct.unpack_from('<9f', data, at))
        (x, y), turn = POSE[bone]
        key[0], key[1], key[5] = key[0] + x, key[1] + y, key[5] + turn
        data[at:at + size] = struct.pack('<9f', *key) * (size // 36)
        at += size
    return bytes(data)


def layers_of(path):
    found = {}
    for layer in json.load(open(path))['objects']:
        if layer['id'] in (FOLLOWER, BENT, CHILD):
            values = {k: v for k, v in layer.items() if k in ('origin', 'angles', 'scale', 'parent', 'attachment') or k.startswith('path')}
            # WE leaves out what is off
            found[layer['id']] = {k: v for k, v in values.items() if v not in (False, 0, None)}
    return found


# WE goes through the scene's place in single precision, which the small numbers below a turned bone show
BONE_SLACK = 2e-4


def far(ours, theirs, slack=2e-6):
    if isinstance(ours, str) and isinstance(theirs, str) and ' ' in theirs:
        a, b = [list(map(float, v.split())) for v in (ours, theirs)]
        return len(a) != len(b) or any(abs(x - y) > max(slack, 1e-6 * abs(y)) for x, y in zip(a, b))
    if isinstance(ours, (int, float)) and isinstance(theirs, (int, float)):
        return abs(ours - theirs) > 1e-6
    return ours != theirs


def differences(ours, theirs, slack=2e-6):
    return ['%d %s: ours %s, WE %s' % (layer, key, ours[layer].get(key), theirs[layer].get(key))
            for layer in theirs for key in sorted(set(ours[layer]) | set(theirs[layer]))
            if far(ours[layer].get(key), theirs[layer].get(key), slack if key == 'origin' else 2e-6)]


def compare(projects, scenes, work):
    env = dict(os.environ, QT_QPA_PLATFORM='offscreen')
    env.pop('DISPLAY', None)
    env.pop('WAYLAND_DISPLAY', None)
    bad = 0
    for project, choices in CHOICES:
        copy = '%s/%s_%s' % (work, project, choices[0][0])
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(projects + '/' + project, copy)
        json.dump([dict(name=n, layer=l, key=k, value=v) for n, l, k, v in choices], open(copy + '/choices.json', 'w'))
        subprocess.run([EDITOR, '--assets', ASSETS, '--path-case', copy], env=env, timeout=120, check=True)
        before = layers_of(copy + '/scene.json')
        for name, layer, key, value in choices:
            ours = layers_of('%s/%s.json' % (copy, name))
            reference = '%s/%s.json' % (scenes, name)
            if not os.path.exists(reference):
                print(name, 'no scene of WE')
                continue
            theirs = layers_of(reference)
            wrong = differences(ours, theirs, BONE_SLACK if project.startswith('bone') else 2e-6)
            if not differences(before, theirs):
                wrong.append('WE changed nothing here')
            bad += bool(wrong)
            print(name, layer, key, value, '-', '; '.join(wrong) or 'same')
            before = theirs
    return bad


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 5 and sys.argv[1] == 'compare':
        sys.exit(1 if compare(*sys.argv[2:]) else 0)
    else:
        sys.exit(__doc__)

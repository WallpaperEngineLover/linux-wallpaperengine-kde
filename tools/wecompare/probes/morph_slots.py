#!/usr/bin/env python3
"""How many blend shapes of a model morph at once, and which: a row of `count` quads, blend shape k lifts quad k, one
clip holds every shape at its own weight. WE 2.9 (SHADERVERSION 82, wallpaper64 2.9.50 `sub_1402C2860`) takes the 16
largest weights; 2.8 took the first 11 active ones.

    morph_slots.py make <outdir> [count]      (default 18; compiled by the real resourcecompiler)
    morph_slots.py read <png> [--we] [count]  which quads are lifted

Weights: shape k at 30 + ((7 k) mod count) * 4 percent, so the smallest are not the last ones.
"""
import json
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import skel_fbx  # noqa: E402

COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


def weight_of(k, count):
    return 30.0 + ((7 * k) % count) * 4.0


def scene_of(count):
    positions, polygons = [], []
    for k in range(count):
        x = k * 1.0 - count / 2.0
        base = len(positions)
        positions += [(x, 0.0, 0.0), (x + 0.8, 0.0, 0.0), (x + 0.8, 0.8, 0.0), (x, 0.8, 0.0)]
        polygons.append([base, base + 1, base + 2, base + 3])
    corners = [positions[i] for poly in polygons for i in poly]
    mesh = dict(name='row', parent=None, positions=positions, polygons=polygons,
                normals=[(0.0, 0.0, 1.0)] * len(corners), uvs=[(0.5, 0.5)] * len(corners),
                weights={0: [(v, 1.0) for v in range(len(positions))]},
                shapes=[dict(name='s%d' % k, channel='s%d' % k, deltas={4 * k + i: (0, 1.5, 0) for i in range(4)})
                        for k in range(count)])
    stack = {'b0': {'R': [(0, 0, 0, 0), (1, 0, 0, 0)]}}
    for k in range(count):
        stack['s%d' % k] = {'D': [(0, weight_of(k, count)), (1, weight_of(k, count))]}
    return dict(bones=[dict(name='b0', parent=None, t=(0, 0, 0))], meshes=[mesh], stacks={'hold': stack})


def make(out, count):
    out = os.path.abspath(out)
    os.makedirs(out + '/models/row', exist_ok=True)
    os.makedirs(out + '/materials/models', exist_ok=True)
    fbx = out + '/models/row/row.fbx'
    open(fbx, 'wb').write(skel_fbx.build(scene_of(count)))
    json.dump({'normals': True, 'tangentspace': True, 'skinning': True}, open(out + '/models/row/row.json', 'w'))
    subprocess.run([COMPILE, 'mdl', fbx, out + '/models/row.mdl'], check=True, capture_output=True)
    shutil.rmtree(out + '/models/row')
    data = open(out + '/models/row.mdl', 'rb').read()
    material = data[data.find(b'materials/'):].split(b'\0')[0].decode()
    os.makedirs(os.path.dirname(os.path.join(out, material)), exist_ok=True)
    json.dump({'passes': [{'blending': 'normal', 'cullmode': 'nocull', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                           'shader': 'generic4', 'combos': {'LIGHTING': 0}, 'constantshadervalues': {'color': '1 1 1'},
                           'textures': ['util/white']}]}, open(os.path.join(out, material), 'w'), indent=1)
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'morph slots', 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    objects = [{'id': 1, 'name': 'model', 'model': 'models/row.mdl', 'origin': '0 0 0', 'angles': '0 0 0',
                'scale': '1 1 1', 'visible': True,
                'animationlayers': [{'additive': False, 'animation': 1, 'blend': 1.0, 'blendin': False, 'blendout': False,
                                     'blendtime': 0.5, 'id': 81, 'name': 'clip', 'rate': 1.0, 'visible': True}]}]
    json.dump({'version': 3, 'camera': {'center': '0 0.8 0', 'eye': '0 0.8 16', 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': 50.0, 'nearz': 0.1, 'farz': 1000.0,
                           'clearcolor': '0.1 0.1 0.1', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '1 1 1', 'skylightcolor': '0 0 0'},
               'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


def read(path, we, count):
    im = Image.open(path).convert('L')
    if we:
        im = im.crop((4, 30, im.width, im.height))
    a = np.asarray(im).astype(int)
    h, w = a.shape
    cols = np.where((a > 128).any(axis=0))[0]
    if len(cols) == 0:
        print('nothing drawn')
        return
    left, right = cols.min(), cols.max()
    lifted = []
    for k in range(count):
        x = int(left + (k + 0.4) / (count - 0.2) * (right - left))
        rows = np.where(a[:, x] > 128)[0]
        lifted.append(int(rows.min()) if len(rows) else -1)
    low = max(lifted)
    flags = ['up' if y < low - 20 else '--' for y in lifted]
    print(' '.join('%d:%s(w%d)' % (k, f, weight_of(k, count)) for k, f in enumerate(flags)))
    print('lifted', flags.count('up'))


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 3 and a[1] == 'make':
        make(a[2], int(a[3]) if len(a) > 3 else 18)
    elif len(a) >= 3 and a[1] == 'read':
        rest = [x for x in a[3:] if x != '--we']
        read(a[2], '--we' in a, int(rest[0]) if rest else 18)
    else:
        sys.exit(__doc__)

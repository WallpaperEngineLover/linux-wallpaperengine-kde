#!/usr/bin/env python3
"""Morphed normals in the SSAO prepass of WE 2.9 at ultra: a floor in front of a wall, compiled by the real
resourcecompiler64, whose blend shape tilts the floor's normals and hardly moves its vertices.

    morph_ssao.py make <outdir> [--weight 100] [--still]      --still: the shape has no normals of its own
    morph_ssao.py read <we ultra> <we disabled> <ours ultra> <ours disabled>

Capture with the rig's ssao at ultra and disabled (with_we_config.py general.user.ssao=ultra), ours with
OURS_ARGS="--ssao ultra". `read` prints the darkening (ultra / disabled) of both, on the floor and on the wall.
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
CELLS = 12


def corner(weight, still):
    positions, polygons, normals = [], [], []
    for wall in (0, 1):
        base = len(positions)
        for j in range(CELLS + 1):
            for i in range(CELLS + 1):
                x, t = 4.0 * i / CELLS - 2.0, 2.4 * j / CELLS
                positions.append((x, t, -1.0) if wall else (x, 0.0, 1.4 - t))
        for j in range(CELLS):
            for i in range(CELLS):
                a = base + j * (CELLS + 1) + i
                polygons.append([a, a + 1, a + CELLS + 2, a + CELLS + 1])
                normals += [(0.0, 0.0, 1.0) if wall else (0.0, 1.0, 0.0)] * 4
    floor = (CELLS + 1) ** 2
    delta = (0.0, 0.2, 0.0) if still else (0.0, 0.2, 0.0, 0.0, -0.4, -0.8)
    shape = dict(name='tilt', channel='tilt', deltas={v: delta for v in range(floor)})
    mesh = dict(name='corner', parent=None, positions=positions, polygons=polygons, normals=normals,
                uvs=[(0.5, 0.5)] * len(normals), weights={0: [(v, 1.0) for v in range(len(positions))]}, shapes=[shape])
    stack = {'b0': {'R': [(0, 0, 0, 0), (1, 0, 0, 0)]}, 'tilt': {'D': [(0, weight), (1, weight)]}}
    return dict(bones=[dict(name='b0', parent=None, t=(0, 0, 0))], meshes=[mesh], stacks={'hold': stack})


def make(out, weight, still):
    out = os.path.abspath(out)
    os.makedirs(out + '/models/corner', exist_ok=True)
    fbx = out + '/models/corner/corner.fbx'
    open(fbx, 'wb').write(skel_fbx.build(corner(weight, still)))
    json.dump({'normals': True, 'tangentspace': True, 'skinning': True}, open(out + '/models/corner/corner.json', 'w'))
    subprocess.run([COMPILE, 'mdl', fbx, out + '/models/corner.mdl'], check=True, capture_output=True)
    shutil.rmtree(out + '/models/corner')
    data = open(out + '/models/corner.mdl', 'rb').read()
    material = os.path.join(out, data[data.find(b'materials/'):].split(b'\0')[0].decode())
    os.makedirs(os.path.dirname(material), exist_ok=True)
    json.dump({'passes': [{'blending': 'normal', 'cullmode': 'nocull', 'depthtest': 'enabled', 'depthwrite': 'enabled', 'shader': 'generic4',
                           'combos': {'LIGHTING': 1}, 'constantshadervalues': {'color': '1 1 1', 'roughness': 1.0, 'metallic': 0.0},
                           'textures': ['util/white']}]}, open(material, 'w'), indent=1)
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'morph ssao', 'general': {'properties': {}}}, open(out + '/project.json', 'w'))
    model = {'id': 1, 'name': 'corner', 'model': 'models/corner.mdl', 'origin': '0 0 0', 'angles': '0 0 0', 'scale': '1 1 1', 'visible': True,
             'animationlayers': [{'additive': False, 'animation': 1, 'blend': 1.0, 'blendin': False, 'blendout': False, 'blendtime': 0.5,
                                  'id': 81, 'name': 'clip', 'rate': 1.0, 'visible': True}]}
    json.dump({'version': 3, 'camera': {'center': '0 0.5 0', 'eye': '0 2.2 3.6', 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': 50.0, 'nearz': 0.1, 'farz': 100.0, 'clearcolor': '0.1 0.1 0.3', 'bloom': False,
                           'cameraparallax': False, 'ambientcolor': '0.7 0.7 0.7', 'skylightcolor': '0.7 0.7 0.7'}, 'objects': [model]},
              open(out + '/scene.json', 'w'), indent=1)


def load(path, we):
    image = Image.open(path).convert('L')
    image = image.crop((4, 30, 1920, 1080)) if we else image.resize((1920, 1058)).crop((0, 0, 1916, 1050))
    return np.asarray(image).astype(float)


def read(paths):
    we = load(paths[0], True) / np.maximum(load(paths[1], True), 1)
    ours = load(paths[2], False) / np.maximum(load(paths[3], False), 1)
    print('      WE     ours   mean |diff|')
    for name, box in (('wall', np.s_[380:485, 560:1360]), ('floor', np.s_[495:600, 560:1360])):
        print('%-5s %.4f %.4f %.4f' % (name, we[box].mean(), ours[box].mean(), np.abs(we[box] - ours[box]).mean()))


if __name__ == '__main__':
    a = sys.argv
    if len(a) > 2 and a[1] == 'make':
        make(a[2], float(a[a.index('--weight') + 1]) if '--weight' in a else 100.0, '--still' in a)
    elif len(a) == 6 and a[1] == 'read':
        read(a[2:])
    else:
        sys.exit(__doc__)

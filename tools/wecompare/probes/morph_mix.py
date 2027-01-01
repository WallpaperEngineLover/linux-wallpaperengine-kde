#!/usr/bin/env python3
"""Blend shape weights when one animation layer mixes several clips (WE 2.9 blend animations): a row of five quads, blend shape k lifts
quad k by weight * 3 units, so a picture gives every weight. Eight copies of the model with other layers on them; clips a and b leave
some shapes out.

    morph_mix.py make <outdir>
    morph_mix.py read <we frame> <ours png>       lift per quad and case (1 = weight 1)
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
COUNT, LIFT, SCALE = 5, 3.0, 85
CLIPS = {'a': (80, 30, None, 100, None), 'b': (20, 90, 60, None, 0), 'c': (50, 50, 40, 70, 30)}


def blend(animation, values, weight=1.0, additive=False):
    return dict(blendanimation=animation, parameters=[{"id": i, "value": v} for i, v in values], blend=weight, additive=additive)


def clip(animation, weight=1.0, additive=False):
    return dict(animation=animation, blend=weight, additive=additive)


CASES = {
    'a b 0.3': [blend(600, [(500, 0.3)])],
    'a b 0.3 half': [blend(600, [(500, 0.3)], 0.5)],
    'c, a b half': [clip(3), blend(600, [(500, 0.3)], 0.5)],
    'c, a b full': [clip(3), blend(600, [(500, 0.3)])],
    'c + a b half': [clip(3), blend(600, [(500, 0.3)], 0.5, True)],
    'c + a b full': [clip(3), blend(600, [(500, 0.3)], 1.0, True)],
    'three': [blend(601, [(500, 0.2), (501, 0.3)])],
    'c, three 0.7': [clip(3), blend(601, [(500, 0.2), (501, 0.3)], 0.7)],
}


def spot(index):
    return 25 + index % 4 * 475, 120 + index // 4 * 500


def compile_model(out):
    positions, polygons = [], []
    for k in range(COUNT):
        base = len(positions)
        positions += [(k, 0.0, 0.0), (k + 0.8, 0.0, 0.0), (k + 0.8, 0.8, 0.0), (k, 0.8, 0.0)]
        polygons.append([base, base + 1, base + 2, base + 3])
    mesh = dict(name='row', parent=None, positions=positions, polygons=polygons, normals=[(0.0, 0.0, 1.0)] * len(positions),
                uvs=[(0.5, 0.5)] * len(positions), weights={0: [(v, 1.0) for v in range(len(positions))]},
                shapes=[dict(name='s%d' % k, channel='s%d' % k, deltas={4 * k + i: (0, LIFT, 0) for i in range(4)}) for k in range(COUNT)])
    stacks = {}
    for name, weights in CLIPS.items():
        stacks[name] = {'b0': {'R': [(0, 0, 0, 0), (1, 0, 0, 0)]}}
        stacks[name].update({'s%d' % k: {'D': [(0, w), (1, w)]} for k, w in enumerate(weights) if w is not None})
    folder = out + '/.compile/models/row'
    os.makedirs(folder, exist_ok=True)
    os.makedirs(out + '/models', exist_ok=True)
    open(folder + '/row.fbx', 'wb').write(skel_fbx.build(dict(bones=[dict(name='b0', parent=None, t=(0, 0, 0))], meshes=[mesh], stacks=stacks)))
    parameters = [{"id": str(i), "name": n, "default": 0.5, "minimum": 0, "maximum": 1} for i, n in ((500, 'x'), (501, 'y'))]
    blends = [{"id": "600", "name": "line", "type": 0, "parameters": ["500"],
               "samples": [{"animation": "1", "threshold": 0}, {"animation": "2", "threshold": 1}]},
              {"id": "601", "name": "plane", "type": 1, "parameters": ["500", "501"],
               "samples": [{"animation": "1", "x": 0, "y": 0}, {"animation": "2", "x": 1, "y": 0}, {"animation": "3", "x": 0, "y": 1}]}]
    json.dump({'normals': True, 'tangentspace': True, 'skinning': True, 'editor': {
        'blendanimationparameters': parameters, 'blendanimations': blends, 'animationstatemachines': []}}, open(folder + '/row.json', 'w'))
    done = subprocess.run([COMPILE, 'mdl', folder + '/row.fbx', out + '/models/row.mdl'], capture_output=True, text=True)
    if not os.path.exists(out + '/models/row.mdl'):
        sys.exit(done.stdout[-600:] + done.stderr[-600:])
    shutil.rmtree(out + '/.compile')


def make(out):
    out = os.path.abspath(out)
    compile_model(out)
    data = open(out + '/models/row.mdl', 'rb').read()
    material = out + '/' + data[data.find(b'materials/'):].split(b'\0')[0].decode()
    os.makedirs(os.path.dirname(material), exist_ok=True)
    json.dump({'passes': [{'blending': 'normal', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled', 'shader': 'generic4',
                           'combos': {'LIGHTING': 0}, 'textures': ['util/white']}]}, open(material, 'w'))
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'morph mix', 'general': {'properties': {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, layers in enumerate(CASES.values()):
        x, y = spot(i)
        shared = dict(blendin=False, blendout=False, blendtime=0.5, name='l', rate=0.0, visible=True)
        objects.append({'id': 10 + i, 'name': 'row%d' % i, 'model': 'models/row.mdl', 'origin': '%d %d 0' % (x, y), 'angles': '0 0 0',
                        'scale': '%d %d %d' % (SCALE, SCALE, SCALE), 'visible': True,
                        'animationlayers': [{**shared, **layer, 'id': 100 + 10 * i + k} for k, layer in enumerate(layers)]})
    json.dump({'version': 3, 'camera': {'center': '0 0 -1', 'eye': '0 0 0', 'up': '0 1 0'},
               'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0 0 0.2', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '1 1 1', 'skylightcolor': '0 0 0'}, 'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


def lifts(path, we):
    picture = Image.open(path).convert('L')
    a = np.asarray(picture.crop((4, 30, 1924, 1088)) if we else picture).astype(int)
    result = []
    for i in range(len(CASES)):
        x, y = spot(i)
        base = 1058 - (y - 11)
        row = []
        for k in range(COUNT):
            column = a[max(0, base - 420):base + 5, int(x + (k + 0.4) * SCALE)]
            lit = np.where(column > 128)[0]
            row.append((len(column) - 5 - lit.min()) / SCALE / LIFT - 0.8 / LIFT if len(lit) else float('nan'))
        result.append(row)
    return np.array(result)


def read(we, ours):
    a, b = lifts(we, True), lifts(ours, False)
    for name, p, q in zip(CASES, a, b):
        print('%-14s WE %s   ours %s %s' % (name, ' '.join('%5.2f' % v for v in p), ' '.join('%5.2f' % v for v in q),
                                            '' if np.allclose(p, q, atol=0.01, equal_nan=True) else '<--'))


if __name__ == '__main__':
    if sys.argv[1:2] == ['make']:
        make(sys.argv[2])
    elif sys.argv[1:2] == ['read']:
        read(*sys.argv[2:4])
    else:
        sys.exit(__doc__)

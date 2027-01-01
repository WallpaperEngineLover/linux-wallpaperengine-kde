#!/usr/bin/env python3
"""Animation layer order keys `autosort` and `index` on a puppet we author ourselves (lwe-editor-tool add-puppet), for a compare with live WE.

    anim_layer_order.py make <outdir> <variant>
    anim_layer_order.py variants
    anim_layer_order.py read <png>          angle of the bar in degrees

The puppet is one bar (red at the root end, blue at the tip) on a bone that turns around its start. Three static clips (rate 0): flat 0 degrees,
up 90, diag 45. Layers apply in list order: a full blend layer replaces the pose, an additive layer adds its angle, so the angle at the end
tells the order PuppetRig::addLayer produced (sub_1401FCC20: autosort goes after the last non additive layer, index at that position).
"""
import json
import math
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool')
CLIPS = {'flat': (1, 0.0), 'up': (2, math.pi / 2), 'diag': (3, math.pi / 4)}

VARIANTS = {
    'base': ([('flat', {}), ('up', {}), ('diag', {})], 45),
    'additive-middle': ([('flat', {}), ('up', {'additive': True}), ('diag', {})], 45),
    'autosort-last': ([('flat', {}), ('up', {'additive': True}), ('diag', {'autosort': True})], 135),
    'autosort-no-effect': ([('flat', {}), ('up', {}), ('diag', {'autosort': True})], 45),
    'index-first': ([('up', {}), ('diag', {}), ('flat', {'index': 0})], 45),
    'index-middle': ([('flat', {}), ('up', {}), ('diag', {'index': 1})], 90),
    'index-clamped': ([('flat', {}), ('up', {}), ('diag', {'index': 7})], 90),
    'index-additive': ([('up', {'additive': True}), ('diag', {}), ('flat', {'index': 0})], 45),
    'no-index-additive': ([('up', {'additive': True}), ('diag', {}), ('flat', {})], 0),
}


def source():
    bones = [{'id': 0, 'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1},
             {'id': 1, 'name': 'bar', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': 0}]
    corners = [('0 0 0', '0 0'), ('192 0 0', '1 0'), ('0 24 0', '0 1'), ('192 24 0', '1 1')]
    vertices = [{'id': i, 'position': p, 'uvs': u, 'indices': '1 0 0 0', 'weights': '1 0 0 0'} for i, (p, u) in enumerate(corners)]
    animations = []
    for name, (clip_id, angle) in CLIPS.items():
        keys = [{'frame': 0, 'value': angle}, {'frame': 1, 'value': angle}]
        animations.append({'id': clip_id, 'name': name, 'mode': 'loop', 'wraploop': True, 'fps': 30, 'length': 2,
                           'bones': [{'id': 1, 'angles': {'c2': keys}}]})
    return {'version': 'PUED0003', 'skinning': True,
            'puppet': {'bones': bones, 'vertices': vertices, 'faces': [[0, 1, 2], [1, 3, 2]]}, 'animations': animations}


def picture(path):
    x = np.linspace(0, 1, 192)
    img = np.zeros((24, 192, 4), dtype=np.uint8)
    img[..., 0] = (255 * (1 - x))[None, :]
    img[..., 2] = (255 * x)[None, :]
    img[..., 3] = 255
    Image.fromarray(img).save(path)


def make(out, variant):
    layers, _ = VARIANTS[variant]
    os.makedirs(out, exist_ok=True)
    run = lambda *args: subprocess.run([TOOL, *args], check=True)
    project = os.path.join(out, 'project')
    shutil.rmtree(project, ignore_errors=True)
    run('new', project, 'anim layer order ' + variant, '512', '512')
    picture(os.path.join(out, 'bar.png'))
    json.dump(source(), open(os.path.join(out, 'bar_source.json'), 'w'))
    run('add-puppet', project, os.path.join(out, 'bar.png'), os.path.join(out, 'bar_source.json'), 'bar')
    path = project + '/scene.json'
    scene = json.load(open(path, encoding='utf-8-sig'))
    obj = next(o for o in scene['objects'] if o.get('name') == 'bar')
    obj['origin'] = '200 140 0'
    ids = max(o['id'] for o in scene['objects']) + 100
    obj['animationlayers'] = []
    for n, (clip, edits) in enumerate(layers):
        layer = {'id': ids + n, 'animation': CLIPS[clip][0], 'blend': 1.0, 'rate': 0.0, 'visible': True, 'additive': False, 'name': clip}
        layer.update(edits)
        obj['animationlayers'].append(layer)
    json.dump(scene, open(path, 'w'), indent=1)
    print(project)


def read(path):
    img = np.asarray(Image.open(path).convert('RGB')).astype(int)
    red = (img[..., 0] > 150) & (img[..., 1] < 60) & (img[..., 2] < 60)
    blue = (img[..., 2] > 150) & (img[..., 0] < 60) & (img[..., 1] < 60)
    if not red.any() or not blue.any():
        print('bar not found')
        return
    r = np.array(np.nonzero(red)).mean(axis=1)
    b = np.array(np.nonzero(blue)).mean(axis=1)
    angle = math.degrees(math.atan2(-(b[0] - r[0]), b[1] - r[1]))
    print('angle %.1f degrees (red at %s, blue at %s)' % (angle, r.round(), b.round()))


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        for name, (layers, angle) in VARIANTS.items():
            print('%-22s expected %4d  %s' % (name, angle, [c + ('+' + ','.join(e) if e else '') for c, e in layers]))

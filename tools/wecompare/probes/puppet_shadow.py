#!/usr/bin/env python3
"""WE 2.9 puppet shadows: a two bone puppet (root priority 0, arm priority 3, compiled by the real resourcecompiler64 2.9
with `"virtualshadowgeometry": true`, format bit 0x4000000) as a lit genericimage4 image layer with `castshadow` over
light_types.py's lit background, under a shadowed directional light.

    puppet_shadow.py make <outdir> [--depth 0.5] [--flat] [--no-cast] [--no-virtual] [--perspective] [--set key=value ...]

`--depth` is the layer's `puppetshadowdepth` (0 = the flat puppet shadow), `--flat` compiles without
virtualshadowgeometry, `--no-cast` leaves castshadow off (the baseline), `--no-virtual` sets no depth at all, `--perspective` shows the scene through a perspective camera that sees the same rectangle, `--control` adds light_types.py's
N square model caster, `--set`
overrides keys of the puppet object (origin, angles, scale, ...).
Render with `render_we.py` (WE_INSTALL=we29, rig config shadows high) and `render_ours.sh` (OURS_ARGS="--shadows high").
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
import light_types  # noqa: E402

COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


def compile_puppet(out, virtual):
    work = out + '/.compile'
    for sub in ('models', 'materials'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
    img = np.zeros((128, 256, 4), np.uint8)
    img[:, :] = [220, 70, 60, 255]
    img[:, 128:] = [60, 210, 80, 255]
    img[40:88, 40:88] = [250, 250, 250, 255]
    Image.fromarray(img, 'RGBA').save(work + '/materials/puppet.png')
    json.dump({'format': 'rgba8888'}, open(work + '/materials/puppet.tex-json', 'w'))
    subprocess.run([COMPILE, 'tex', work + '/materials/puppet.png', out + '/materials/puppet.tex', work + '/materials/puppet.tex-json'],
                   check=True, stdout=subprocess.DEVNULL)
    shutil.copy(out + '/materials/puppet.tex', work + '/materials/puppet.tex')
    json.dump({'passes': [{'shader': 'genericimage4', 'textures': ['puppet'], 'blending': 'translucent'}]},
              open(work + '/materials/puppet.json', 'w'))
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1, 'priority': 0, 'id': 0},
             {'name': 'arm', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': 0, 'priority': 3, 'id': 1}]
    vertices = []
    for i, (x, y) in enumerate([(0, 0), (128, 0), (0, 128), (128, 128), (256, 0), (256, 128)]):
        vertices.append({'id': i, 'position': '%d %d 0' % (x - 128, y - 64), 'offset': '0 0 0', 'uvs': '%g %g' % (x / 256, 1 - y / 128),
                         'indices': '1 0 0 0' if x == 256 else '0 0 0 0', 'weights': '1 0 0 0'})
    puppet = dict(texture='materials/puppet', material='puppet', bones=bones, vertices=vertices,
                  faces=[[0, 1, 2], [1, 3, 2], [1, 4, 3], [4, 5, 3]], facepriorities=[0, 0, 1, 1])
    if virtual:
        puppet['virtualshadowgeometry'] = True
    json.dump({'version': 'PUED0003', 'skinning': True, 'puppet': puppet}, open(work + '/models/puppet.json', 'w'))
    subprocess.run([COMPILE, 'mdl', work + '/models/puppet.json', out + '/models/puppet.mdl'], check=True, stdout=subprocess.DEVNULL)
    shutil.rmtree(work)


def make(out, depth, virtual, cast, overrides, control=False, perspective=False):
    out = os.path.abspath(out)
    light_types.make(out, 'ldirectional', shadow=True, lightconfig=True, lit_bg=True)
    compile_puppet(out, virtual)
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled',
                           'shader': 'genericimage4', 'combos': {'LIGHTING': 1}, 'constantshadervalues': {}, 'textures': ['puppet']}]},
              open(out + '/materials/puppet.json', 'w'))
    json.dump({'material': 'materials/puppet.json', 'puppet': 'models/puppet.mdl', 'width': 256, 'height': 128},
              open(out + '/models/puppet_layer.json', 'w'))
    scene = json.load(open(out + '/scene.json'))
    scene['objects'] = [o for o in scene['objects'] if o.get('name') != 'caster']
    for o in scene['objects']:
        if o.get('name') == 'l1':
            o.update({'cascadedistance0': 1500.0, 'cascadedistance1': 3000.0, 'cascadedistance2': 6000.0})
    if control:
        scene['objects'].append({'id': 80, 'name': 'caster', 'model': 'models/N square/N square.mdl', 'origin': '500 450 150',
                                 'scale': '200 200 200', 'angles': '20 30 0', 'visible': True, 'castshadow': True,
                                 'locktransforms': False, 'parallaxDepth': '0 0'})
    layer = {'id': 90, 'name': 'puppet', 'image': 'models/puppet_layer.json', 'origin': '1000 450 150', 'scale': '2 2 2',
             'angles': '0 0 0', 'size': '256 128', 'visible': True, 'castshadow': cast}
    if depth is not None:
        layer['puppetshadowdepth'] = depth
    layer.update(overrides or {})
    scene['objects'].append(layer)
    if perspective:
        scene['general'].update({'orthogonalprojection': None, 'fov': 56.7415, 'nearz': 1.0, 'farz': 10000.0})
        scene['camera'] = {'center': '960 540 0', 'eye': '960 540 1000', 'up': '0 1 0'}
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 3 and a[1] == 'make':
        overrides = {k: (float(v) if v.replace('.', '', 1).replace('-', '', 1).isdigit() else v.replace('_', ' '))
                     for k, v in (x.split('=', 1) for x in a[a.index('--set') + 1:] if '=' in x)} if '--set' in a else None
        make(a[2], None if '--no-virtual' in a else float(a[a.index('--depth') + 1]) if '--depth' in a else 0.5,
             '--flat' not in a, '--no-cast' not in a, overrides, '--control' in a, '--perspective' in a)
    else:
        sys.exit(__doc__)

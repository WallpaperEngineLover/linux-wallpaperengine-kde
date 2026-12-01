#!/usr/bin/env python3
"""Compiles texture channel puppets with the real resourcecompiler64.exe and with lwe-editor-tool and compares the files
(editor notes 88): the channel mesh (flag 2, 28 or 44 byte vertices) and the counted float tracks of MDLA.

    compare_channels.py <lwe-editor-tool> [out dir]
"""
import copy
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


def key(frame, value, **extra):
    k = {'frame': frame, 'value': value, 'back': {'enabled': False, 'x': 0, 'y': 0},
         'front': {'enabled': False, 'x': 0, 'y': 0}, 'step': False}
    k.update(extra)
    return k


def main():
    tool = os.path.abspath(sys.argv[1])
    out = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else '/tmp/we_compare_channels')
    for sub in ('models', 'materials', 'out', 'ours'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    width, height = 100, 90
    img = np.zeros((height, width, 4), np.uint8)
    img[10:80, 12:90] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888', 'nonpoweroftwo': True}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    json.dump({'passes': [{'shader': 'puppettexturechannels', 'blending': 'normal', 'textures': ['c', 'c_channelmap'],
                           'combos': {'BLENDROWCOUNT': 1}}]}, open(out + '/materials/c_channelmap.json', 'w'))
    subprocess.run([COMPILE, 'tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json'],
                   capture_output=True)
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]
    quad = [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '0 0 0 0', 'weights': '1 0 0 0'}
            for i, (p, u) in enumerate([('0 0 0', '0 0'), ('64 0 0', '1 0'), ('0 64 0', '0 1'), ('64 64 0', '1 1')])]

    def element(flipped, x0, y0, x1, y1, u0, v0, u1, v1):
        return {'flipped': flipped, 'posx0': x0, 'posy0': y0, 'posx1': x1, 'posy1': y1,
                'uvx0': u0, 'uvy0': v0, 'uvx1': u1, 'uvy1': v1}

    channels = {'material': 'materials/c_channelmap.json', 'channels': [
        {'id': 7, 'elements': [element(False, 10, 20, 50, 60, 0.0, 0.0, 1.0, 0.5)]},
        {'id': 9, 'elements': [element(True, 30.5, 40.25, 90, 70, 0.0, 0.5, 1.0, 1.0),
                               element(False, 1, 2, 3, 4, 0.1, 0.2, 0.3, 0.4)]},
        {'id': 0, 'elements': [element(False, 1, 1, 2, 2, 0, 0, 1, 1)]},
        {'id': 11, 'elements': []},
        {'id': 12}]}
    base = {'version': 'PUED0002', 'puppet': dict(texture='materials/c', material='c', bones=bones, vertices=quad,
                                                  faces=[[0, 1, 2], [1, 3, 2]], facepriorities=[0, 0]),
            'texturechannels': channels}
    anim = [{'id': 1, 'name': 'a', 'mode': 'loop', 'fps': 10, 'length': 6, 'bones': [],
             'texturechannels': [{'id': 7, 'animation': [key(0, 0.0), key(6, 1.0)]},
                                 {'id': 9, 'animation': [key(0, 0.5), key(3, 0.25), key(6, 0.9)]},
                                 {'id': 99, 'animation': [key(0, 1.0)]}]}]
    variants = {}
    variants['plain'] = copy.deepcopy(base)
    v = copy.deepcopy(base); v['skinning'] = True; variants['skin'] = v
    v = copy.deepcopy(base); v['animations'] = anim; variants['anim'] = v
    v = copy.deepcopy(v); v['skinning'] = True; variants['anim_skin'] = v
    v = copy.deepcopy(v); v['animations'][0]['wraploop'] = True; variants['anim_loop'] = v
    v = copy.deepcopy(variants['anim']); v['animations'][0]['mode'] = 'once'; variants['anim_once'] = v
    v = copy.deepcopy(base); v['texturechannels']['material'] = 'materials/c_channelmap'; variants['material_no_json'] = v
    v = copy.deepcopy(base); v['materialbasedirectory'] = 'materials/'; variants['basedir'] = v
    v = copy.deepcopy(base); v['texturechannels']['material'] = ''; variants['no_material'] = v
    v = copy.deepcopy(base)
    v['texturechannels']['channels'] = [dict(c) for c in channels['channels']] + [
        {'id': 20 + i, 'elements': [element(False, i, i, i + 5, i + 5, 0, 0, 1, 1)]} for i in range(5)]
    variants['six_channels'] = v
    bad = 0
    for name, doc in variants.items():
        src = '%s/models/%s.json' % (out, name)
        json.dump(doc, open(src, 'w'))
        real = '%s/out/%s.mdl' % (out, name)
        ours = '%s/ours/%s.mdl' % (out, name)
        for f in (real, ours):
            if os.path.exists(f):
                os.unlink(f)
        subprocess.run([COMPILE, 'mdl', src, real], capture_output=True)
        r = subprocess.run([tool, 'mdl', src, ours, out + '/materials/c.png'], capture_output=True, text=True)
        if not os.path.exists(real):
            print('%-18s compiler wrote nothing' % name)
            continue
        if not os.path.exists(ours):
            print('%-18s ours failed: %s' % (name, (r.stdout + r.stderr).strip()[-120:]))
            bad += 1
            continue
        a, b = open(real, 'rb').read(), open(ours, 'rb').read()
        if a == b:
            print('%-18s identical (%d bytes)' % (name, len(a)))
        else:
            first = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
            print('%-18s DIFFERENT real %d ours %d first byte %d' % (name, len(a), len(b), first))
            bad += 1
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()

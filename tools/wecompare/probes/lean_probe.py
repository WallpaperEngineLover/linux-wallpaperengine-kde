#!/usr/bin/env python3
"""Which bone does a face lean on? Rigid two bone meshes with the joints at chosen places; prints the part ranges the
real compiler writes (we_compile.sh mdl). Editor notes 89: lean = max (heaviest bone, first bone whose joint lies in the
face's connected piece).

    lean_probe.py [out dir] [case ...]
"""
import json
import os
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


class R:
    def __init__(s, d):
        s.d, s.o = d, 0

    def u32(s):
        v = struct.unpack_from('<I', s.d, s.o)[0]
        s.o += 4
        return v

    def u8(s):
        v = s.d[s.o]
        s.o += 1
        return v

    def s(s):
        e = s.d.index(b'\0', s.o)
        v = s.d[s.o:e].decode()
        s.o = e + 1
        return v


def parts_of(path):
    d = open(path, 'rb').read()
    r = R(d)
    r.s(); r.u32(); r.u32(); r.u32(); r.s()
    r.u32(); r.o += 24; r.u32()
    n = r.u32()
    r.o += n
    ib = r.u32()
    idx = struct.unpack_from('<%dH' % (ib // 2), d, r.o)
    r.o += ib
    if r.u8():
        r.u32()
        n = r.u32()
        r.o += n
    parts = []
    if r.u8():
        n = r.u32()
        parts = [struct.unpack_from('<4I', d, r.o + 16 * k) for k in range(n // 16)]
    return list(idx), parts


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_lean'
    only = sys.argv[2:]
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    img = np.zeros((128, 128, 4), np.uint8)
    img[16:112, 16:112] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888'}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    subprocess.run([COMPILE, 'tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json'],
                   capture_output=True)
    grid = [(x * 20, y * 20) for y in range(3) for x in range(3)]
    faces = [[0, 1, 4], [0, 4, 3], [1, 2, 4], [2, 5, 4], [3, 4, 6], [4, 7, 6], [4, 5, 8], [4, 8, 7]]

    def doc(root, arm, bone_of, ids=True, skinning=True, uvs=False):
        bones = [{'name': 'root', 'origin': '%g %g 0' % root, 'angles': '0 0 0', 'parent': -1},
                 {'name': 'arm', 'origin': '%g %g 0' % arm, 'angles': '0 0 0', 'parent': 0}]
        if ids:
            bones[0]['id'] = 0
            bones[1]['id'] = 1
        verts = [{'id': i, 'position': '%g %g 0' % p, 'offset': '0 0 0', 'uvs': '%g %g' % (p[0] / 40 * .9 + .05, p[1] / 40 * .9 + .05),
                  'indices': '%d 0 0 0' % bone_of(i), 'weights': '1 0 0 0'} for i, p in enumerate(grid)]
        d = {'version': 'PUED0002', 'puppet': dict(texture='materials/c', material='c', bones=bones, vertices=verts,
                                                    faces=faces, facepriorities=[0] * len(faces))}
        if skinning:
            d['skinning'] = True
        return d

    half = lambda i: 1 if grid[i][0] >= 20 else 0
    cases = {
        'root_out_arm_in': doc((-50, -50), (10, 10), half),
        'root_in_arm_in': doc((10, 10), (30, 30), half),
        'root_in_arm_out': doc((10, 10), (90, 90), half),
        'root_out_arm_out': doc((-50, -50), (90, 90), half),
        'root_vertex_arm_vertex': doc((0, 0), (20, 20), half),
        'root_in_arm_in_noids': doc((10, 10), (30, 30), half, ids=False),
        'root_out_arm_in_noids': doc((-50, -50), (10, 10), half, ids=False),
        'all_root_arm_in': doc((-50, -50), (10, 10), lambda i: 0),
        'all_arm_root_in': doc((10, 10), (90, 90), lambda i: 1),
        'root_out_arm_in_unskinned': doc((-50, -50), (10, 10), half, skinning=False),
        'root_in_arm_in_unskinned': doc((10, 10), (30, 30), half, skinning=False),
    }
    spots = {'a': (0, 0), 'b': (20, 0), 'c': (20, 20), 'ab': (10, 0), 'bc': (20, 10), 'ca': (10, 10),
             'inner': (14, 6), 'outer': (-5, -5), 'cornerX': (40, 0), 'edgeX': (40, 20), 'mid_left': (0, 20),
             'mid_top': (20, 40)}
    for key, spot in spots.items():
        cases['spot_' + key] = doc(spot, (30, 30), half)
    flipped = [[f[0], f[2], f[1]] for f in faces]
    for key, spot in spots.items():
        d = doc(spot, (30, 30), half)
        d['puppet']['faces'] = flipped
        cases['cw_' + key] = d
    for arm in ((30, 10), (10, 30), (25, 5), (35, 35), (30, 30), (5, 5), (15, 5)):
        cases['rootzero_arm_%d_%d' % arm] = doc((0, 0), arm, half)
    if only and only[0] == 'all':
        only = []
    if only and only[0] == 'spots':
        only = [k for k in cases if k.startswith('spot_') or k.startswith('cw_')]
    if only and only[0] == 'rootzero':
        only = [k for k in cases if k.startswith('rootzero')]
    for name, d in cases.items():
        if only and name not in only:
            continue
        src = '%s/models/%s.json' % (out, name)
        json.dump(d, open(src, 'w'))
        mdl = '%s/out/%s.mdl' % (out, name)
        if os.path.exists(mdl):
            os.unlink(mdl)
        subprocess.run([COMPILE, 'mdl', src, mdl], capture_output=True)
        if not os.path.exists(mdl):
            print('%-26s FAILED' % name)
            continue
        idx, parts = parts_of(mdl)
        verdict = ''
        tool = os.environ.get('TOOL')
        if tool:
            ours = '%s/out/%s.ours.mdl' % (out, name)
            if os.path.exists(ours):
                os.unlink(ours)
            subprocess.run([tool, 'mdl', src, ours], capture_output=True)
            verdict = ' identical' if os.path.exists(ours) and open(ours, 'rb').read() == open(mdl, 'rb').read() else ' DIFFERENT'
        print('%-26s parts %s%s' % (name, [(p[0], p[2], p[3]) for p in parts], verdict))


if __name__ == '__main__':
    main()

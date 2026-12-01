#!/usr/bin/env python3
"""Compiles hand written puppet sources (PUED0002 json) with the real resourcecompiler64.exe -mdl
(tools/wecompare/wine/we_compile.sh) and prints what came out: vertex and triangle count, vertex layout.

    compile_puppet.py [out dir]

Case 'quad' gives the compiler its own vertices and faces, the others leave them out so it builds a mesh
from the texture's alpha (OpenCV 4.4.0 inside the compiler: contours, approximation, Subdiv2D) with the
given subdivision and padding. A 128x128 disc of radius 50 is the texture.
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


def sh(*args):
    return subprocess.run([COMPILE, *args], capture_output=True, text=True)


def read_mesh(path):
    d = open(path, 'rb').read()
    k = d.index(b'\x0f\x00\x00\x00')
    while True:
        fmt, vb = struct.unpack_from('<II', d, k)
        if fmt == 0xf and 0 < vb < 10 ** 7 and vb % 48 == 0:
            break
        k = d.index(b'\x0f\x00\x00\x00', k + 1)
    v = np.frombuffer(d, dtype='<f4', count=vb // 4, offset=k + 8).reshape(-1, 12)
    ib, = struct.unpack_from('<I', d, k + 8 + vb)
    idx = np.frombuffer(d, dtype='<u2', count=ib // 2, offset=k + 12 + vb).reshape(-1, 3)
    return v, idx


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_compile_puppet'
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    y, x = np.mgrid[0:128, 0:128]
    img = np.zeros((128, 128, 4), np.uint8)
    img[(x - 64) ** 2 + (y - 64) ** 2 < 50 ** 2] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888'}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    sh('tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json')
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]
    quad = [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '0 0 0 0', 'weights': '1 0 0 0'}
            for i, (p, u) in enumerate([('0 0 0', '0 0'), ('64 0 0', '1 0'), ('0 64 0', '0 1'), ('64 64 0', '1 1')])]
    cases = {
        'quad': {'vertices': quad, 'faces': [[0, 1, 2], [1, 3, 2]], 'facepriorities': [0, 0]},
        'sub0': {'subdivision': 0},
        'sub2': {'subdivision': 2},
        'sub4': {'subdivision': 4},
        'sub4pad8': {'subdivision': 4, 'padding': 8},
    }
    for name, extra in cases.items():
        puppet = dict(texture='materials/c', material='c', bones=bones, **extra)
        src = '%s/models/%s.json' % (out, name)
        json.dump({'version': 'PUED0002', 'puppet': puppet}, open(src, 'w'))
        mdl = '%s/out/%s.mdl' % (out, name)
        if os.path.exists(mdl):
            os.unlink(mdl)
        r = sh('mdl', src, mdl)
        if not os.path.exists(mdl):
            print('%-9s FAILED %s' % (name, (r.stdout + r.stderr).strip().splitlines()[-2:]))
            continue
        v, idx = read_mesh(mdl)
        print('%-9s %6d bytes, %4d vertices, %4d triangles, first vertex %s' % (
            name, os.path.getsize(mdl), len(v), len(idx), np.round(v[0], 2).tolist()))


if __name__ == '__main__':
    main()

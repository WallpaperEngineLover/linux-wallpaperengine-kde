#!/usr/bin/env python3
"""Compiles a four vertex quad puppet with blend shapes through the real resourcecompiler64.exe -mdl
(tools/wecompare/wine/we_compile.sh) and decodes the MDMP section the compiler wrote.

    compile_blendshapes.py [out dir]

What it shows (checked 2026-11-15):
  - a blend shape is only written when it has "scriptaccess": true (or an expression uses it with weight > 0.001),
  - every vertex of a written shape needs {id, offset "x y z", alpha},
  - the mesh gets vertex format bit 0x10000 (position.w = the vertex's 1-based morph slot, slots are numbered over
    the shapes in file order and over each shape's vertices in file order), the mesh flag word gets 0x1000,
  - MDMP0001 layout: NUL terminated tag, u32 end offset (file size - 1), u16 shape count, f32 scale (the largest
    offset length over all shapes), u32 slot count, then per shape u64 id, name NUL, u32 byte count, int16 x3 per
    slot (offset / scale * 32767, zeros for the slots of other shapes), u32 byte count, uint16 alpha per slot
    (alpha * 32767, 32767 for slots of other shapes), and one NUL byte at the end.
"""
import json
import os
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compile_puppet as cp  # noqa: E402


def decode_mdmp(d):
    s = d.index(b'MDMP0001')
    p = s + 9
    end, count = struct.unpack_from('<IH', d, p)
    p += 6
    scale, slots = struct.unpack_from('<fI', d, p)
    p += 8
    shapes = []
    for _ in range(count):
        sid, = struct.unpack_from('<Q', d, p)
        p += 8
        e = d.index(b'\0', p)
        name = d[p:e].decode()
        p = e + 1
        nb, = struct.unpack_from('<I', d, p)
        p += 4
        off = np.frombuffer(d, '<i2', nb // 2, p).reshape(-1, 3) / 32767.0 * scale
        p += nb
        nb, = struct.unpack_from('<I', d, p)
        p += 4
        alpha = np.frombuffer(d, '<u2', nb // 2, p) / 32767.0
        p += nb
        shapes.append((sid, name, off, alpha))
    return end, scale, slots, shapes


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_compile_blendshapes'
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    y, x = np.mgrid[0:128, 0:128]
    img = np.zeros((128, 128, 4), np.uint8)
    img[(x - 64) ** 2 + (y - 64) ** 2 < 50 ** 2] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888'}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    cp.sh('tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json')
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]
    quad = [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '0 0 0 0', 'weights': '1 0 0 0'}
            for i, (p, u) in enumerate([('0 0 0', '0 0'), ('64 0 0', '1 0'), ('0 64 0', '0 1'), ('64 64 0', '1 1')])]
    shapes = [
        {'id': 1, 'name': 'smile', 'scriptaccess': True, 'vertices': [{'id': 0, 'offset': '1.5 2.5 3.5', 'alpha': 0.25}]},
        {'id': 2, 'name': 'frown', 'scriptaccess': True,
         'vertices': [{'id': 1, 'offset': '-8 0 0', 'alpha': 1.0}, {'id': 2, 'offset': '0 4 0', 'alpha': 0.5}]},
    ]
    puppet = dict(texture='materials/c', material='c', bones=bones, vertices=quad, faces=[[0, 1, 2], [1, 3, 2]],
                  facepriorities=[0, 0], blendshapes=shapes)
    src = out + '/models/bs.json'
    json.dump({'version': 'PUED0002', 'puppet': puppet}, open(src, 'w'))
    mdl = out + '/out/bs.mdl'
    if os.path.exists(mdl):
        os.unlink(mdl)
    cp.sh('mdl', src, mdl)
    if not os.path.exists(mdl):
        sys.exit('compile failed')
    d = open(mdl, 'rb').read()
    end, scale, slots, got = decode_mdmp(d)
    print('file %d bytes, MDMP end offset %d, scale %.4f, %d slots' % (len(d), end, scale, slots))
    for sid, name, off, alpha in got:
        print(' shape %d %-6s offsets %s alpha %s' % (sid, name, np.round(off, 3).tolist(), np.round(alpha, 3).tolist()))


if __name__ == '__main__':
    main()

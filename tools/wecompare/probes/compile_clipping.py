#!/usr/bin/env python3
"""Compiles puppets with clipping masks through the real resourcecompiler64.exe (we_compile.sh mdl, WE_COMPILE_CWD_ROOT=1:
the mask picture is found relative to the project root) and prints the part ranges and clipping records
(editor notes 88).

    compile_clipping.py [out dir]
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


def sh(*args, **env):
    e = dict(os.environ)
    e.update(env)
    return subprocess.run([COMPILE, *args], capture_output=True, text=True, env=e)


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

    def skip(s, n):
        s.o += n


def dump(path):
    d = open(path, 'rb').read()
    r = R(d)
    magic = r.s()
    r.u32(); r.u32()
    mc = r.u32()
    for i in range(mc):
        r.s()
        fl = r.u32()
        if fl & 2:
            r.u32()
        if fl & 4:
            r.u32()
        r.skip(24)
        r.u32()
        r.skip(r.u32())
        ib = r.u32()
        idx = struct.unpack_from('<%dH' % (ib // 2), d, r.o)
        r.skip(ib)
        print('  index', list(idx))
        if r.u8():
            r.u32()
            r.skip(r.u32())
        if r.u8():
            n = r.u32()
            parts = [struct.unpack_from('<4I', d, r.o + 16 * k) for k in range(n // 16)]
            r.skip(n)
            print('  parts (bone, order, first, count):', parts)
        else:
            print('  no part ranges')
        n = r.u32()
        for _ in range(n):
            rid = struct.unpack_from('<Q', d, r.o)[0]
            r.o += 8
            mask = r.s()
            flags = r.u32()
            t = [r.u32() for _ in range(r.u32())]
            s_ = [r.u32() for _ in range(r.u32())]
            print('  record id', rid, 'mask', repr(mask), 'flags', hex(flags), 'targets', t, 'sources', s_)
    return len(d)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_compile_clipping'
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    img = np.zeros((128, 128, 4), np.uint8)
    img[16:112, 16:112] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888'}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    sh('tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json')
    mask = np.zeros((64, 64, 4), np.uint8)
    mask[:32, :32] = [255, 255, 255, 255]
    Image.fromarray(mask, 'RGBA').save(out + '/materials/m1.png')
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]
    pts = [('0 0 0', '0 0'), ('64 0 0', '1 0'), ('0 64 0', '0 1'), ('64 64 0', '1 1'), ('128 0 0', '2 0'),
           ('128 64 0', '2 1')]

    def verts(islands):
        return [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '0 0 0 0', 'weights': '1 0 0 0',
                 **({'vertexisland': islands[i]} if islands.get(i) is not None else {})}
                for i, (p, u) in enumerate(pts)]

    all4 = {0: 5, 1: 5, 2: 5, 3: 5}
    variants = {
        'one_island': dict(islands=all4),
        'partial_island': dict(islands={0: 5, 1: 5}),
        'invert': dict(islands=all4, invert=True),
        'hide': dict(islands=all4, hide=True),
        'invert_hide': dict(islands=all4, invert=True, hide=True),
    }
    for blend in ('Additive', 'ADDITIVE', 'add', 'additive2', ' additive', 'additive '):
        variants['blend_%s' % blend] = dict(islands=all4, blend=blend)
    only = os.environ.get('ONLY')
    if only:
        variants = {k: v for k, v in variants.items() if k in only.split(',')}
    for name, opt in variants.items():
        puppet = dict(texture='materials/c', material='c', bones=bones, vertices=verts(opt['islands']),
                      faces=[[0, 1, 2], [1, 3, 2], [1, 4, 3], [4, 5, 3]], facepriorities=[0, 0, 0, 0],
                      clippingmasks=[{'id': 3, 'texture': 'm1', 'invert': opt.get('invert', False),
                                      'hidemaskgeometry': opt.get('hide', False)}],
                      vertexislands=[{'id': 5, 'clippingmaskid': 3, 'clippingmaskblendmode': opt.get('blend', 'normal')}])
        src = '%s/models/%s.json' % (out, name)
        json.dump({'version': 'PUED0002', 'puppet': puppet}, open(src, 'w'))
        mdl = '%s/out/%s.mdl' % (out, name)
        if os.path.exists(mdl):
            os.unlink(mdl)
        sh('mdl', src, mdl, WE_COMPILE_CWD_ROOT='1')
        if not os.path.exists(mdl):
            print(name, 'FAILED')
            continue
        print(name)
        dump(mdl)


if __name__ == '__main__':
    main()

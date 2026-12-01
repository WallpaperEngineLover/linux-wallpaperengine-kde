#!/usr/bin/env python3
"""Compiles a hand written puppet with `texturechannels` through the real resourcecompiler64.exe (we_compile.sh mdl) and
prints the channel mesh it appends (editor notes 88): vertex stride 44 (position, blend index uvec4, uv + normalised
position), indices, the mesh flag word and the group count word, the material path.

    compile_channels.py [out dir]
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
    fmt, mpm, mc = r.u32(), r.u32(), r.u32()
    print(' ', magic, hex(fmt), 'meshes', mc, 'size', len(d))
    for i in range(mc):
        mats = [r.s() for _ in range(mpm)]
        fl = r.u32()
        extra = r.u32() if fl & 2 else None
        if fl & 4:
            r.u32()
        aux24 = d[r.o:r.o + 24]
        r.o += 24
        f2 = r.u32()
        vb = r.u32()
        vs = r.o
        r.skip(vb)
        ib = r.u32()
        is_ = r.o
        r.skip(ib)
        print('  mesh', i, mats, 'flags', hex(fl), 'extra', extra, 'fmt', hex(f2), 'vb', vb, 'ib', ib, 'aux24', aux24.hex())
        if fl & 2:
            stride = 44 if f2 & 0x800000 else 28
            for v in range(vb // stride):
                x, y, z = struct.unpack_from('<3f', d, vs + stride * v)
                if stride == 44:
                    bi = struct.unpack_from('<4I', d, vs + stride * v + 12)
                    uv = struct.unpack_from('<4f', d, vs + stride * v + 28)
                else:
                    bi = None
                    uv = struct.unpack_from('<4f', d, vs + stride * v + 12)
                print('   v', v, (x, y, z), bi, [round(c, 5) for c in uv])
            print('   idx', struct.unpack_from('<%dH' % (ib // 2), d, is_))
        if r.u8():
            r.u32()
            r.skip(r.u32())
        if r.u8():
            r.skip(r.u32())
        n = r.u32()
        for _ in range(n):
            r.o += 8
            r.s()
            r.u32()
            r.skip(4 * r.u32())
            r.skip(4 * r.u32())


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_compile_channels'
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    img = np.zeros((128, 128, 4), np.uint8)
    img[16:112, 16:112] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888'}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    json.dump({'passes': [{'shader': 'puppettexturechannels', 'blending': 'normal', 'textures': ['c', 'c_channelmap'],
                           'combos': {'BLENDROWCOUNT': 1}}]}, open(out + '/materials/c_channelmap.json', 'w'))
    sh('tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json')
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]
    quad = [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '0 0 0 0', 'weights': '1 0 0 0'}
            for i, (p, u) in enumerate([('0 0 0', '0 0'), ('64 0 0', '1 0'), ('0 64 0', '0 1'), ('64 64 0', '1 1')])]
    channels = {'material': 'materials/c_channelmap.json', 'channels': [
        {'id': 7, 'elements': [{'flipped': False, 'posx0': 10, 'posy0': 20, 'posx1': 50, 'posy1': 60,
                                'uvx0': 0.0, 'uvy0': 0.0, 'uvx1': 1.0, 'uvy1': 0.5}]},
        {'id': 9, 'elements': [{'flipped': True, 'posx0': 30, 'posy0': 40, 'posx1': 90, 'posy1': 100,
                                'uvx0': 0.0, 'uvy0': 0.5, 'uvx1': 1.0, 'uvy1': 1.0},
                               {'flipped': False, 'posx0': 1, 'posy0': 2, 'posx1': 3, 'posy1': 4,
                                'uvx0': 0.1, 'uvy0': 0.2, 'uvx1': 0.3, 'uvy1': 0.4}]}]}
    cases = {'chan': {}, 'chan_anim': {'anim': True}, 'chan_skin': {'skin': True}}
    for name, opt in cases.items():
        puppet = dict(texture='materials/c', material='c', bones=bones, vertices=quad, faces=[[0, 1, 2], [1, 3, 2]],
                      facepriorities=[0, 0])
        doc = {'version': 'PUED0002', 'puppet': puppet, 'texturechannels': channels}
        if opt.get('skin'):
            doc['skinning'] = True
        if opt.get('anim'):
            doc['animations'] = [{'id': 1, 'name': 'a', 'mode': 'loop', 'fps': 10, 'length': 4, 'bones': [],
                                  'texturechannels': [{'id': 7, 'animation': [
                                      {'frame': 0, 'value': 0.0, 'back': {'enabled': False, 'x': 0, 'y': 0},
                                       'front': {'enabled': False, 'x': 0, 'y': 0}, 'step': False},
                                      {'frame': 4, 'value': 1.0, 'back': {'enabled': False, 'x': 0, 'y': 0},
                                       'front': {'enabled': False, 'x': 0, 'y': 0}, 'step': False}]}]}]
        src = '%s/models/%s.json' % (out, name)
        json.dump(doc, open(src, 'w'))
        mdl = '%s/out/%s.mdl' % (out, name)
        if os.path.exists(mdl):
            os.unlink(mdl)
        r = sh('mdl', src, mdl)
        if not os.path.exists(mdl):
            print(name, 'FAILED', (r.stdout + r.stderr).strip().splitlines()[-3:])
            continue
        print(name)
        dump(mdl)


if __name__ == '__main__':
    main()

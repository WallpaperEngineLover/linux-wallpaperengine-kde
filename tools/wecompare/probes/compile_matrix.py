#!/usr/bin/env python3
"""Compiles generated images with the real resourcecompiler64.exe (tools/wecompare/wine/we_compile.sh) under
several .tex-json option sets and prints what the encoder wrote: TEXI format and flags, texture and image
size, mip count and each mip's size. Shows what an own texture encoder has to reproduce.

    compile_matrix.py [out dir] [case ...]      (no case: all)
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

FORMATS = {0: 'ARGB8888', 1: 'RGB888', 2: 'RGB565', 4: 'DXT5', 6: 'DXT3', 7: 'DXT1', 8: 'RG88', 9: 'R8'}


def make_images(d):
    rng = np.random.default_rng(1)
    y, x = np.mgrid[0:64, 0:64]
    grad = np.stack([x * 4, y * 4, (x + y) * 2, np.full_like(x, 255)], -1).astype(np.uint8)
    Image.fromarray(grad, 'RGBA').save(os.path.join(d, 'opaque64.png'))
    a = grad.copy()
    a[..., 3] = (x * 4).astype(np.uint8)
    Image.fromarray(a, 'RGBA').save(os.path.join(d, 'alpha64.png'))
    n = rng.integers(0, 255, (60, 100, 4), dtype=np.uint8)
    n[..., 3] = 255
    Image.fromarray(n, 'RGBA').save(os.path.join(d, 'npot100x60.png'))
    g = rng.integers(0, 255, (256, 256), dtype=np.uint8)
    Image.fromarray(g, 'L').save(os.path.join(d, 'gray256.png'))
    big = rng.integers(0, 255, (300, 300, 4), dtype=np.uint8)
    Image.fromarray(big, 'RGBA').save(os.path.join(d, 'big300.png'))


CASES = {
    'opaque-default': ('opaque64.png', None),
    'alpha-default': ('alpha64.png', None),
    'npot-default': ('npot100x60.png', None),
    'gray-default': ('gray256.png', None),
    'big-default': ('big300.png', None),
    'opaque-dxt5': ('opaque64.png', {'format': 'dxt5'}),
    'opaque-dxt1': ('opaque64.png', {'format': 'dxt1'}),
    'opaque-rgb888': ('opaque64.png', {'format': 'rgb888'}),
    'opaque-rgba8888': ('opaque64.png', {'format': 'rgba8888'}),
    'opaque-r8': ('opaque64.png', {'format': 'r8'}),
    'opaque-rg88': ('opaque64.png', {'format': 'rg88'}),
    'opaque-nomip': ('opaque64.png', {'nomip': True}),
    'opaque-halfmip': ('opaque64.png', {'halfmip': True}),
    'opaque-clamp': ('opaque64.png', {'clampuvs': True}),
    'opaque-nointerp': ('opaque64.png', {'nointerpolation': True}),
    'npot-crop': ('npot100x60.png', {'croptoaspectratio': True}),
    'npot-nomip': ('npot100x60.png', {'nomip': True}),
    'big-nomip': ('big300.png', {'nomip': True}),
    'big-dxt5': ('big300.png', {'format': 'dxt5'}),
}


def cstring(d, p):
    e = d.index(b'\0', p)
    return d[p:e].decode('latin-1'), e + 1


def read_tex(path):
    d = open(path, 'rb').read()
    magic, p = cstring(d, 0)
    out = {'container': magic, 'bytes': len(d)}
    texi, p = cstring(d, p)
    fmt, flags, tw, th, iw, ih, unk = struct.unpack_from('<7I', d, p)
    p += 28
    out.update(texi=texi, format=FORMATS.get(fmt, fmt), flags=hex(flags), tex=(tw, th), image=(iw, ih), unk=hex(unk))
    texb, p = cstring(d, p)
    images, = struct.unpack_from('<I', d, p)
    p += 4
    out['texb'] = texb
    out['images'] = images
    if texb == 'TEXB0004':
        out['imageFormat'], out['mp4'] = struct.unpack_from('<iI', d, p)
        p += 8
    elif texb == 'TEXB0003':
        out['imageFormat'], = struct.unpack_from('<i', d, p)
        p += 4
    sizes = []
    for _ in range(images):
        count, = struct.unpack_from('<I', d, p)
        p += 4
        out['mips'] = count
        for _ in range(count):
            w, h, comp, unc, csz = struct.unpack_from('<5I', d, p)
            p += 20
            sizes.append((w, h, 'lz4' if comp else 'raw', unc, csz))
            p += csz
    out['sizes'] = sizes
    return out


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_compile_matrix'
    want = sys.argv[2:] or list(CASES)
    os.makedirs(out, exist_ok=True)
    make_images(out)
    for name in want:
        img, opts = CASES[name]
        src = os.path.join(out, img)
        tex = os.path.join(out, name + '.tex')
        optfile = None
        if opts is not None:
            optfile = os.path.join(out, name + '.opts.json')
            json.dump(opts, open(optfile, 'w'))
        if os.path.exists(tex):
            os.unlink(tex)
        cmd = [COMPILE, 'tex', src, tex] + ([optfile] if optfile else [])
        r = subprocess.run(cmd, capture_output=True, text=True)
        if not os.path.exists(tex):
            print('%-18s FAILED %s' % (name, (r.stdout + r.stderr).strip().splitlines()[-2:]))
            continue
        t = read_tex(tex)
        print('%-18s %s flags %s tex %s image %s imgfmt %s mips %d %s' % (
            name, t['format'], t['flags'], t['tex'], t['image'], t.get('imageFormat'), t['mips'],
            ' '.join('%dx%d:%d' % (w, h, u) for w, h, c, u, s in t['sizes'][:3])))


if __name__ == '__main__':
    main()

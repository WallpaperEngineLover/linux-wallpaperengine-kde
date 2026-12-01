#!/usr/bin/env python3
"""Checks the mip filter of resourcecompiler64's texture encoder (sub_140059AD0) against its output: RGB is the
2x2 box average, alpha is 255 * pow(box average / 255, 1.333) (exponent 0x3faa9fbe).

    mip_filter.py [out dir]
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compile_matrix import COMPILE, cstring

import struct

try:
    import lz4.block as lz4b
except ImportError:
    lz4b = None


def mips(path):
    d = open(path, 'rb').read()
    _, p = cstring(d, 0)
    _, p = cstring(d, p)
    p += 28
    texb, p = cstring(d, p)
    images, = struct.unpack_from('<I', d, p)
    p += 4 + (8 if texb == 'TEXB0004' else 4)
    out = []
    count, = struct.unpack_from('<I', d, p)
    p += 4
    for _ in range(count):
        w, h, comp, unc, csz = struct.unpack_from('<5I', d, p)
        p += 20
        raw = d[p:p + csz]
        p += csz
        if comp:
            raw = lz4b.decompress(raw, uncompressed_size=unc)
        out.append((w, h, raw))
    return out


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_mip_filter'
    os.makedirs(out, exist_ok=True)
    rng = np.random.default_rng(3)
    img = rng.integers(0, 256, (32, 32, 4), dtype=np.uint8)
    img[..., 3] = np.linspace(0, 255, 32, dtype=np.uint8)[None, :].repeat(32, 0)
    src = os.path.join(out, 'mipsrc.png')
    Image.fromarray(img, 'RGBA').save(src)
    opts = os.path.join(out, 'mip.opts.json')
    json.dump({'format': 'rgba8888'}, open(opts, 'w'))
    tex = os.path.join(out, 'mip.tex')
    if os.path.exists(tex):
        os.unlink(tex)
    subprocess.run([COMPILE, 'tex', src, tex, opts], capture_output=True, text=True)
    m = mips(tex)
    print('mips', [(w, h, len(r)) for w, h, r in m])
    w, h, raw = m[0]
    base = np.frombuffer(raw, np.uint8).reshape(h, w, 4).astype(np.float32)
    w1, h1, raw1 = m[1]
    got = np.frombuffer(raw1, np.uint8).reshape(h1, w1, 4).astype(np.float32)
    box = (base[0::2, 0::2] + base[0::2, 1::2] + base[1::2, 0::2] + base[1::2, 1::2]) * 0.25
    pred = box.copy()
    pred[..., 3] = 255 * np.power(box[..., 3] / 255, 1.333)
    print('level0 equals source:', np.array_equal(base.astype(np.uint8), img))
    print('rgb max diff', np.abs(got[..., :3] - np.floor(pred[..., :3])).max())
    print('alpha max diff (pow)', np.abs(got[..., 3] - np.floor(pred[..., 3])).max(),
          'plain box', np.abs(got[..., 3] - np.floor(box[..., 3])).max())


if __name__ == '__main__':
    main()

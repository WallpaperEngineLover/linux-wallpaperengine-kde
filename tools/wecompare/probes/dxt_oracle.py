#!/usr/bin/env python3
"""dxt_oracle.py <out dir> [count]: random pictures through the real resourcecompiler64.exe as dxt1 / dxt3 / dxt5 (no mipmaps) for the
block encoder port. Writes <out>/<case>.png and <case>.<format>.tex, and <case>.<format>.blocks (the raw 16 / 8 byte blocks of
the 64 x 64 picture) so a test can compare an encoder block by block.

Cases: smooth gradients, noise, a few flat colours, a picture with transparent holes, ramps in one channel.
"""
import os
import random
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


def cases(count, rng):
    y, x = np.mgrid[0:64, 0:64]
    for n in range(count):
        kind = n % 8
        img = np.zeros((64, 64, 4), np.uint8)
        if kind == 0:
            img[..., 0] = x * 4
            img[..., 1] = y * 4
            img[..., 2] = rng.randrange(256)
            img[..., 3] = 255
        elif kind == 1:
            img = rng.choices(range(256), k=64 * 64 * 4)
            img = np.array(img, np.uint8).reshape(64, 64, 4)
        elif kind == 2:
            palette = np.array([[rng.randrange(256) for _ in range(4)] for _ in range(rng.randrange(2, 5))], np.uint8)
            img = palette[np.array([rng.randrange(len(palette)) for _ in range(64 * 64)])].reshape(64, 64, 4)
        elif kind == 3:
            img[..., :3] = np.array([rng.randrange(256) for _ in range(3)], np.uint8)
            img[..., 3] = (np.sin(x / 5.0) * 127 + 128).astype(np.uint8)
        elif kind == 4:
            img[..., :3] = rng.choices(range(256), k=64 * 64 * 3) and np.array(rng.choices(range(256), k=64 * 64 * 3), np.uint8).reshape(64, 64, 3)
            img[..., 3] = 255
            img[(x // 8 + y // 8) % 3 == 0, 3] = 0
        elif kind == 5:
            ch = rng.randrange(4)
            img[..., ch] = (x * 4 + y) % 256
            img[..., 3] = np.where(ch == 3, img[..., 3], 255)
        elif kind == 6:
            base = np.array([rng.randrange(256) for _ in range(4)], np.int32)
            noise = np.array(rng.choices(range(-6, 7), k=64 * 64 * 4)).reshape(64, 64, 4)
            img = np.clip(base + noise, 0, 255).astype(np.uint8)
        else:
            img[..., 0] = (x * 4 + rng.randrange(8)) % 256
            img[..., 1] = (255 - y * 4)
            img[..., 2] = ((x + y) * 2) % 256
            img[..., 3] = 255 - (x * y) // 16
        yield 'c%03d' % n, img


def blocks_of(tex, size):
    d = open(tex, 'rb').read()
    k = d.index(b'TEXB0004') + 9 + 32
    k += 4
    return d[k:k + 64 * 64 // 16 * size]


def main():
    out = sys.argv[1]
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 16
    rng = random.Random(5)
    os.makedirs(out, exist_ok=True)
    for name, img in cases(count, rng):
        png = os.path.join(out, name + '.png')
        Image.fromarray(img, 'RGBA').save(png)
        for fmt, size in (('dxt5', 16), ('dxt1', 8), ('dxt3', 16)):
            work = os.path.join(out, 'w_' + name + '_' + fmt)
            os.makedirs(work, exist_ok=True)
            src = os.path.join(work, name + '.png')
            Image.fromarray(img, 'RGBA').save(src)
            open(os.path.join(work, name + '.tex-json'), 'w').write('{"format": "%s", "nomip": true}' % fmt)
            tex = os.path.join(out, name + '.' + fmt + '.tex')
            subprocess.run([COMPILE, 'tex', src, tex], capture_output=True)
            if os.path.exists(tex):
                open(os.path.join(out, name + '.' + fmt + '.blocks'), 'wb').write(blocks_of(tex, size))
    print('done', len(os.listdir(out)))


if __name__ == '__main__':
    main()

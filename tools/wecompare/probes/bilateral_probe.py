#!/usr/bin/env python3
"""The compiler's bilateral filter against a numpy version of what TextureCompiler.cpp does (bilateralFiltered).

    bilateral_probe.py <workdir> [kernel strength ...]

Makes a noisy 64 x 64 picture with a step edge, compiles it with resourcecompiler64 under Wine (wine/we_compile.sh) for
each kernel / strength pair (default: 5 10, 5 40, 5 150, 9 20, 3 20), decodes the texture and prints the mean difference
to the numpy filter (sigma space kernel / 5, sigma colour 255 * sqrt (3) / strength, repeated borders, floor). The keys
are `bilateralfilterkernel` and `bilateralfilterstrength`; a larger strength filters less.
"""
import os, random, subprocess, sys
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = HERE + '/../wine/we_compile.sh'
DECODE = HERE + '/../../decode_tex.py'


def numpy_filter(src, k, strength):
    r = k // 2
    pad = np.pad(src, ((r, r), (r, r), (0, 0)), mode='edge')
    sigma_space = k / 5.0
    sigma_colour = 255.0 * np.sqrt(3.0) / strength
    h, w, _ = src.shape
    num = np.zeros_like(src)
    den = np.zeros((h, w, 1))
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            nb = pad[r + dy:r + dy + h, r + dx:r + dx + w]
            d2 = ((nb - src) ** 2).sum(axis=2, keepdims=True)
            wgt = np.exp(-d2 / (2 * sigma_colour ** 2)) * np.exp(-(dx * dx + dy * dy) / (2 * sigma_space ** 2))
            num += wgt * nb
            den += wgt
    return np.floor(num / den)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    work = sys.argv[1]
    os.makedirs(work, exist_ok=True)
    pairs = [tuple(map(int, sys.argv[i:i + 2])) for i in range(2, len(sys.argv) - 1, 2)] or [(5, 10), (5, 40), (5, 150), (9, 20), (3, 20)]
    random.seed(3)
    img = Image.new('RGB', (64, 64))
    for y in range(64):
        for x in range(64):
            base = (200, 60, 60) if x < 32 else (40, 90, 200)
            n = random.randint(-30, 30)
            img.putpixel((x, y), tuple(max(0, min(255, c + n)) for c in base))
    png = work + '/noisy.png'
    img.save(png)
    src = np.array(img).astype(float)
    for k, s in pairs:
        opts = work + '/o_%d_%d.json' % (k, s)
        open(opts, 'w').write('{"format":"rgba8888","nomip":true,"nonpoweroftwo":true,"clampuvs":true,'
                              '"bilateralfilterkernel":%d,"bilateralfilterstrength":%d}' % (k, s))
        tex = work + '/k%d_s%d.tex' % (k, s)
        raw = work + '/k%d_s%d.raw' % (k, s)
        subprocess.run([COMPILE, 'tex', png, tex, opts], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run([sys.executable, DECODE, tex, raw], check=True, stdout=subprocess.DEVNULL)
        real = np.fromfile(raw, dtype=np.uint8).reshape(64, 64, 4)[:, :, :3].astype(float)
        print('kernel %d strength %d: mean |difference| to the numpy filter %.3f (to the unfiltered picture %.3f)'
              % (k, s, np.abs(real - numpy_filter(src, k, s)).mean(), np.abs(real - src).mean()))


if __name__ == '__main__':
    main()

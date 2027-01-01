#!/usr/bin/env python3
"""Automatic meshes of random pictures with soft edges (blurred or scaled up shapes) through the real
resourcecompiler64.exe and through lwe-editor-tool: both files have to be byte identical.

The compiler cuts its mask from the compiled sheet, so the pictures go through every texture format (by seed).

    soft_sheets.py [work dir [first seed [last seed]]]
"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import cv2
import numpy as np
from PIL import Image

import appearance_sheet as sheets
import compile_appearances as ca


FORMATS = ('rgba8888', 'dxt5', 'bc7', 'dxt1')


def picture(seed):
    rng = np.random.default_rng(seed)
    plane = np.zeros((ca.H, ca.W), np.float32)
    for _ in range(rng.integers(1, 4)):
        middle = (int(rng.integers(30, 220)), int(rng.integers(25, 100)))
        size = (int(rng.integers(8, 40)), int(rng.integers(8, 30)))
        cv2.ellipse(plane, middle, size, float(rng.integers(0, 180)), 0, 360, 255, -1)
    if seed % 2:
        plane = cv2.GaussianBlur(plane, (0, 0), float(rng.uniform(.5, 4)))
    else:
        small = cv2.resize(plane, (64, 32), interpolation=cv2.INTER_AREA)
        plane = np.minimum(plane, cv2.resize(small, (ca.W, ca.H), interpolation=cv2.INTER_LINEAR))
    return np.rint(plane).astype(np.uint8), int(rng.integers(0, 9)) if seed % 3 else 0, int(rng.integers(0, 3))


def one(work, seed):
    alpha, padding, subdivision = picture(seed)
    root = os.path.join(work, str(seed))
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(root, sub), exist_ok=True)
    pixels = np.zeros((ca.H, ca.W, 4), np.uint8)
    pixels[..., :3], pixels[..., 3] = [200, 120, 60], alpha
    Image.fromarray(pixels).save(root + '/materials/sheet.png')
    texture = FORMATS[seed // 2 % len(FORMATS)]
    json.dump({'format': texture}, open(root + '/materials/sheet.tex-json', 'w'))
    sheets.compile_we('tex', root + '/materials/sheet.png', root + '/materials/sheet.tex', root + '/materials/sheet.tex-json')
    document = ca.without_groups(ca.automatic([ca.group()]))
    document['puppet'].update(padding=padding, subdivision=subdivision)
    source, real, mine = root + '/models/a.json', root + '/out/a.mdl', root + '/out/a.mine.mdl'
    json.dump(document, open(source, 'w'))
    for path in (real, mine):
        if os.path.exists(path):
            os.unlink(path)
    sheets.compile_we('mdl', source, real)
    ours = subprocess.run([ca.TOOL, 'mdl', source, mine, root + '/materials/sheet.png'], capture_output=True)
    if not os.path.exists(real) or not os.path.exists(mine):
        return (os.path.exists(real) == os.path.exists(mine) and ours.returncode == 1,
                'seed %d WE %s, ours %s, ended with %d' % (seed, os.path.exists(real), os.path.exists(mine), ours.returncode))
    a, b = open(real, 'rb').read(), open(mine, 'rb').read()
    return a == b, 'seed %d %s padding %d subdivision %d: %d / %d bytes' % (seed, texture, padding, subdivision, len(a), len(b))


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'soft_sheets_work')
    first, last = (int(v) for v in (sys.argv[2:4] + ['0', '100'][len(sys.argv[2:4]):]))
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        results = list(pool.map(lambda seed: one(work, seed), range(first, last)))
    for same, text in results:
        if not same:
            print(text)
    print('%d of %d identical' % (sum(same for same, _ in results), len(results)))


if __name__ == '__main__':
    main()

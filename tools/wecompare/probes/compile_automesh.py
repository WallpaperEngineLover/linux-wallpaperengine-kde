#!/usr/bin/env python3
"""Automatic puppet meshes through the real resourcecompiler64.exe: test shapes x (subdivision, padding, holes), one .mdl each.

    compile_automesh.py <work dir> [--quick]

Writes <work dir>/images/<shape>.pgm (the alpha plane, for the reference harness), <work dir>/out/<case>.mdl and <work dir>/cases.json
(case -> shape, subdivision, padding, holes). The puppet has one bone and no vertices, so the compiler builds the mesh from the texture's alpha.
Compare with `automesh_compare.py` (OpenCV 4.4.0 harness) or lwe-editor-tool.
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


def shapes():
    y, x = np.mgrid[0:128, 0:128]
    out = {}
    disc = np.zeros((128, 128), np.uint8)
    disc[(x - 64) ** 2 + (y - 64) ** 2 < 50 ** 2] = 255
    out['disc'] = disc
    ring = disc.copy()
    ring[(x - 64) ** 2 + (y - 64) ** 2 < 20 ** 2] = 0
    out['ring'] = ring
    img = Image.new('L', (96, 80), 0)
    ImageDraw.Draw(img).polygon([(8, 8), (40, 8), (40, 50), (88, 50), (88, 72), (8, 72)], fill=255)
    out['lshape'] = np.array(img)
    img = Image.new('L', (128, 128), 0)
    star = []
    for k in range(10):
        r = 58 if k % 2 == 0 else 24
        a = -np.pi / 2 + k * np.pi / 5
        star.append((64 + r * np.cos(a), 66 + r * np.sin(a)))
    ImageDraw.Draw(img).polygon(star, fill=255)
    out['star'] = np.array(img)
    rng = np.random.RandomState(5)
    field = np.zeros((128, 128), np.float64)
    for _ in range(7):
        cx, cy, s = rng.uniform(30, 98), rng.uniform(30, 98), rng.uniform(14, 26)
        field += np.exp(-((x - cx) ** 2 + (y - cy) ** 2) / (2 * s * s))
    out['blob'] = ((field > 0.6) * 255).astype(np.uint8)
    two = np.zeros((128, 128), np.uint8)
    two[(x - 36) ** 2 + (y - 64) ** 2 < 24 ** 2] = 255
    two[(x - 96) ** 2 + (y - 64) ** 2 < 20 ** 2] = 255
    out['two'] = two
    soft = np.clip(255 * (50 - np.sqrt((x - 64) ** 2 + (y - 64) ** 2)) / 6, 0, 255).astype(np.uint8)
    out['soft'] = soft
    return out


def main():
    work = os.path.abspath(sys.argv[1])
    quick = '--quick' in sys.argv
    for sub in ('images', 'models', 'materials', 'out'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
    cases = {}
    plan = []
    for name, alpha in shapes().items():
        h, w = alpha.shape
        rgba = np.zeros((h, w, 4), np.uint8)
        rgba[..., 0] = 200
        rgba[..., 1] = 60
        rgba[..., 2] = 60
        rgba[..., 3] = alpha
        Image.fromarray(rgba, 'RGBA').save('%s/materials/%s.png' % (work, name))
        with open('%s/images/%s.pgm' % (work, name), 'wb') as f:
            f.write(b'P5\n%d %d\n255\n' % (w, h) + alpha.tobytes())
        json.dump({'format': 'rgba8888'}, open('%s/materials/%s.tex-json' % (work, name), 'w'))
        json.dump({'passes': [{'shader': 'genericimage2', 'textures': [name], 'blending': 'translucent'}]}, open('%s/materials/%s.json' % (work, name), 'w'))
        subprocess.run([COMPILE, 'tex', '%s/materials/%s.png' % (work, name), '%s/materials/%s.tex' % (work, name),
                        '%s/materials/%s.tex-json' % (work, name)], capture_output=True)
        for sub in ((0, 2) if quick else (0, 1, 2, 4)):
            for pad in ((0, 4) if quick else (0, 2, 4, 8)):
                for holes in ((False, True) if name in ('ring', 'blob', 'two') else (False,)):
                    plan.append((name, sub, pad, holes))
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]
    for name, sub, pad, holes in plan:
        case = '%s_s%d_p%d%s' % (name, sub, pad, '_h' if holes else '')
        puppet = {'texture': 'materials/' + name, 'material': name, 'bones': bones, 'subdivision': sub, 'padding': pad, 'holes': holes}
        src = '%s/models/%s.json' % (work, case)
        json.dump({'version': 'PUED0002', 'puppet': puppet}, open(src, 'w'))
        mdl = '%s/out/%s.mdl' % (work, case)
        if os.path.exists(mdl):
            os.unlink(mdl)
        subprocess.run([COMPILE, 'mdl', src, mdl], capture_output=True)
        ok = os.path.exists(mdl)
        cases[case] = {'shape': name, 'subdivision': sub, 'padding': pad, 'holes': holes, 'ok': ok}
        print('%-24s %s' % (case, 'ok' if ok else 'FAILED'), flush=True)
    json.dump(cases, open(work + '/cases.json', 'w'), indent=1)


if __name__ == '__main__':
    main()

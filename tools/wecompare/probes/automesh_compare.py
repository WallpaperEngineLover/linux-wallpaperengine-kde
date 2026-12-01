#!/usr/bin/env python3
"""Compares the automatic meshes of the real compiler (compile_automesh.py's out/*.mdl) with a program that prints one triangle per line
(`x0 y0 x1 y1 x2 y2` in image pixels): the OpenCV 4.4.0 reference harness or `lwe-editor-tool automesh`.

    automesh_compare.py <work dir> <program> [case ...]

The program is run as `<program> <alpha.pgm> <subdivision> <padding> <holes>`. Per case: oracle triangle and vertex counts, how many
oracle triangles appear in the program's output (as vertex sets within 0.01) and whether the triangle order is the same.
"""
import json
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compile_puppet as cp  # noqa: E402


def oracle(mdl, w, h):
    v, idx = cp.read_mesh(mdl)
    pts = np.stack([v[:, 10] * w, v[:, 11] * h], 1)
    return v, idx, [[tuple(pts[i]) for i in tri] for tri in idx]


def same_triangle(a, b, tol=0.002):
    """Same three vertices in any order, each within tol (the oracle's positions went through float32 uvs)."""
    pa = sorted((float(x), float(y)) for x, y in a)
    pb = sorted((float(x), float(y)) for x, y in b)
    return all(abs(p[0] - q[0]) < tol and abs(p[1] - q[1]) < tol for p, q in zip(pa, pb))


def main():
    work, prog = os.path.abspath(sys.argv[1]), sys.argv[2]
    cases = json.load(open(work + '/cases.json'))
    wanted = sys.argv[3:] or sorted(cases)
    total = same = 0
    for name in wanted:
        info = cases[name]
        if not info['ok']:
            print('%-24s no oracle' % name)
            continue
        pgm = '%s/images/%s.pgm' % (work, info['shape'])
        with open(pgm, 'rb') as f:
            f.readline()
            w, h = map(int, f.readline().split())
        v, idx, theirs = oracle('%s/out/%s.mdl' % (work, name), w, h)
        run = subprocess.run([prog, pgm, str(info['subdivision']), str(info['padding']), '1' if info['holes'] else '0'], capture_output=True, text=True)
        mine = [[(a[0], a[1]), (a[2], a[3]), (a[4], a[5])] for a in (list(map(float, l.split())) for l in run.stdout.splitlines() if l.strip())]
        # the compiler meshes the vertically flipped alpha plane: its uv * size is (x, height - y) of the program's output
        t2 = [[(x, h - y) for x, y in tri] for tri in theirs]
        hit = sum(1 for t in t2 if any(same_triangle(t, m) for m in mine))
        flip, dx, dy = True, 0.0, 0.0
        order = [same_triangle(a, b) for a, b in zip(t2, mine)]
        total += 1
        same += (hit == len(t2) == len(mine))
        print('%-24s oracle %3d tris %3d verts | program %3d tris | oracle tris found %3d%s | same order %d of %d' % (
            name, len(idx), len(v), len(mine), hit, '', sum(order), len(order)))
    print('%d of %d cases with the same triangle set' % (same, total))


if __name__ == '__main__':
    main()

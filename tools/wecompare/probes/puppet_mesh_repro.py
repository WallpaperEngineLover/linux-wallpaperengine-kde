#!/usr/bin/env python3
"""Rebuilds the automatic puppet mesh of resourcecompiler64.exe 2.8.42 (sub_140009F90) with OpenCV and compares it
with what the real compiler wrote (tools/wecompare/probes/compile_puppet.py's oracle).

The compiler's steps, read from the decompile and the disassembly:
  1. alpha plane, border of padding + 1 pixels (constant 0), GaussianBlur (2 * padding + 1)^2 with sigma 0, threshold > 8
  2. findContours (RETR_CCOMP with holes, RETR_EXTERNAL without) with CHAIN_APPROX_TC89_L1
  3. approxPolyDP epsilon 2.0, closed; every edge longer than diagonal / 10 gets floor(length / (diagonal / 10))
     evenly spaced extra points
  4. Delaunay (Subdiv2D) of those points plus four far corners; contour edges missing from the triangulation get
     their midpoint inserted and the triangulation is redone, at most 200 rounds
  5. triangles whose centroid lies inside the outer contour (and not inside a hole) are kept
  6. `subdivision` (0..4) refinement rounds: triangles at or above the area threshold get three points (vertex +
     0.666 * (centroid - vertex)), the others their centroid; the triangulation is redone
Output coordinates are the bordered image's minus (padding + 1).
"""
import math
import sys

import cv2
import numpy as np


def mask_from_alpha(alpha, padding):
    k = 2 * padding + 1
    b = padding + 1
    m = cv2.copyMakeBorder(alpha, b, b, b, b, cv2.BORDER_CONSTANT, value=0)
    m = cv2.GaussianBlur(m, (k, k), 0)
    _, m = cv2.threshold(m, 8, 255, cv2.THRESH_BINARY)
    return m.astype(np.uint8), b


def contours_of(mask, holes):
    mode = cv2.RETR_CCOMP if holes else cv2.RETR_EXTERNAL
    cs, hier = cv2.findContours(mask, mode, cv2.CHAIN_APPROX_TC89_L1)
    outer, inner = [], []
    for i, c in enumerate(cs):
        parent = hier[0][i][3] if hier is not None else -1
        (outer if parent < 0 else inner).append(c)
    return outer, inner


def polyline(c, diag):
    ap = cv2.approxPolyDP(c, 2.0, True).reshape(-1, 2).astype(np.float32)
    if len(ap) < 3:
        return None
    step = diag / 10.0
    out = []
    n = len(ap)
    for i in range(n):
        p, q = ap[i], ap[(i + 1) % n]
        out.append(p)
        k = int(math.floor(float(np.linalg.norm(q - p)) / step))
        for j in range(1, k + 1):
            out.append(p + (q - p) * (j / (k + 1.0)))
    return np.array(out, np.float32)


def delaunay(points, rect_pad):
    xs, ys = points[:, 0], points[:, 1]
    r = (int(xs.min() - rect_pad), int(ys.min() - rect_pad), int(xs.max() - xs.min() + 2 * rect_pad + 2),
         int(ys.max() - ys.min() + 2 * rect_pad + 2))
    sd = cv2.Subdiv2D(r)
    for p in points:
        sd.insert((float(p[0]), float(p[1])))
    return sd.getTriangleList().reshape(-1, 3, 2)


def has_edge(tris, a, b, tol=0.001):
    for t in tris:
        for i in range(3):
            p, q = t[i], t[(i + 1) % 3]
            if (np.abs(p - a) < tol).all() and (np.abs(q - b) < tol).all():
                return True
            if (np.abs(p - b) < tol).all() and (np.abs(q - a) < tol).all():
                return True
    return False


def auto_mesh(alpha, subdivision=0, padding=0, holes=True):
    h, w = alpha.shape
    subdivision = max(0, min(4, subdivision))
    padding = max(0, min(200, padding))
    mask, border = mask_from_alpha(alpha, padding)
    diag = math.hypot(w, h)
    outer, inner = contours_of(mask, holes)
    rings = [polyline(c, diag) for c in outer + inner]
    rings = [r for r in rings if r is not None]
    n_outer = len([c for c in outer if len(cv2.approxPolyDP(c, 2.0, True)) >= 3])
    big = padding + 1000
    corners = np.array([[-big, -big], [w + big, -big], [w + big, h + big], [-big, h + big]], np.float32)
    extra = []

    def triangulate():
        parts = rings + ([np.array(extra, np.float32)] if extra else []) + [corners]
        return delaunay(np.concatenate(parts), big)

    def recover():
        tris = triangulate()
        for _ in range(200):
            missing = False
            for ri, ring in enumerate(rings):
                merged = []
                for i in range(len(ring)):
                    merged.append(ring[i])
                    a_, b_ = ring[i], ring[(i + 1) % len(ring)]
                    if not has_edge(tris, a_, b_):
                        merged.append((a_ + b_) / 2)
                        missing = True
                rings[ri] = np.array(merged, np.float32)
            if not missing:
                break
            tris = triangulate()
        return tris

    def inside(c, p):
        return cv2.pointPolygonTest(c.reshape(-1, 1, 2), (float(p[0]), float(p[1])), False)

    def keep(t):
        cen = t.mean(axis=0)
        if not any(inside(r, cen) >= 0 for r in rings[:n_outer]):
            return False
        return not any(inside(r, cen) > 0 for r in rings[n_outer:])

    kept = [t for t in recover() if keep(t)]
    for rnd in range(subdivision):
        areas = np.array([abs(float(np.cross(t[1] - t[0], t[2] - t[0]))) / 2 for t in kept])
        lo, hi = float(areas.min()), float(areas.max())
        big_thr = max((hi - lo) * 0.5 + lo, w * h * 0.005)
        low = (0.1 if rnd else 0.001) * (hi - lo) + lo
        for t, a_ in zip(kept, areas):
            if a_ >= 1.0 and a_ >= low:
                cen = t.mean(axis=0)
                if a_ >= big_thr:
                    extra += [(v + (cen - v) * 0.666).tolist() for v in t]
                else:
                    extra.append(cen.tolist())
        kept = [t for t in recover() if keep(t)]
    return [t - border for t in kept]


def main():
    sys.path.insert(0, __file__.rsplit('/', 1)[0])
    import compile_puppet as cp
    from PIL import Image
    path, mdl = sys.argv[1], sys.argv[2]
    sub = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    pad = int(sys.argv[4]) if len(sys.argv) > 4 else 0
    alpha = np.array(Image.open(path).convert('RGBA'))[:, :, 3]
    h, w = alpha.shape
    mine = auto_mesh(alpha, sub, pad)
    v, idx = cp.read_mesh(mdl)
    theirs = np.stack([v[:, 10] * w, v[:, 11] * h], 1)
    A = np.array([p for t in mine for p in t.tolist()], np.float32)
    best = None
    for dx in (-1, -0.5, 0, 0.5, 1):
        for dy in (-1, -0.5, 0, 0.5, 1):
            T = theirs + np.array([dx, dy], np.float32)
            d = np.min(np.linalg.norm(T[:, None, :] - A[None, :, :], axis=2), axis=1)
            score = int((d < 0.05).sum())
            if best is None or score > best[0]:
                best = (score, dx, dy, float(d.max()))
    print('mine: %d triangles, %d points; oracle: %d triangles, %d vertices; best shift %s; oracle vertices found '
          'within 0.05: %d, worst distance %.3f' % (len(mine), len({tuple(np.round(p, 3)) for p in A.tolist()}),
                                                    len(idx), len(v), best[1:3], best[0], best[3]))


if __name__ == '__main__':
    main()

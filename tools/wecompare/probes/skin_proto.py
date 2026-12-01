#!/usr/bin/env python3
"""Prototype of the editor's automatic bone weights (wallpaperui sub_14031F550, editor notes 83) checked against the oracle cases of
skin_oracle.py.

    skin_proto.py <case dir> <name> [...]
"""
import math
import sys

import numpy as np

sys.path.insert(0, __file__.rsplit('/', 1)[0])
import skin_oracle as so

TAU = 6.2831855
QUIRK = True
REACH = True
STAGES = [(True, True), (False, True), (False, False)]
INPLACE = False
PROP_SKIP = 'gt'
PROP_F = 1.0
BESTRULE = 'min'
SEEDKEY = 'both'
F32 = True


def angle(dx, dy):
    return math.atan2(dy, dx)


class Mesh:
    def __init__(self, c):
        self.P = c['pos'][:, :2].astype(np.float64)
        self.T = c['idx']
        n = len(self.P)
        self.nb = [dict() for _ in range(n)]
        self.wedges = [[] for _ in range(n)]
        for i, j, k in self.T:
            for a, b, d in ((i, j, k), (j, k, i), (k, i, j)):
                self.nb[a].setdefault(int(b), 1)
                self.nb[a].setdefault(int(d), 1)
        for i, j, k in self.T:
            for a, b, d in ((i, j, k), (j, k, i), (k, i, j)):
                a1 = angle(*(self.P[b] - self.P[a]))
                a2 = angle(*(self.P[d] - self.P[a]))
                if a1 > a2:
                    a2 += TAU
                self.wedges[a].append((a1, a2))


def in_tri(p, a, b, c):
    if F32:
        f32 = np.float32
        p, a, b, c = [(f32(q[0]), f32(q[1])) for q in (p, a, b, c)]
    def s(p1, p2, p3):
        return (p3[0] - p2[0]) * (p1[1] - p2[1]) - (p3[1] - p2[1]) * (p1[0] - p2[0])
    d1, d2, d3 = s(p, a, b), s(p, b, c), s(p, c, a)
    f = lambda v: ((1 if v > 0 else 0) - (1 if v < 0 else 0)) >= 0
    return f(d1) == f(d2) == f(d3)


VIS = {'cmp': 'le', 'pre': False, 'hop': 'best', 'cos': 0.1, 'wedge': 'incl'}


def visible(m, d, seg, v, bone_pos):
    cur = v
    steps = 0
    while True:
        steps += 1
        if steps > 400:
            return False
        ang = angle(d[0], d[1])
        w = m.wedges[cur]
        if not w:
            return False
        if VIS['wedge'] == 'incl':
            okw = any((lo <= ang <= hi) or (lo <= ang + TAU <= hi) for lo, hi in w)
        else:
            okw = any((lo < ang < hi) or (lo < ang + TAU < hi) for lo, hi in w)
        if not okw:
            return False
        best, bc = -1, VIS['cos']
        for n in m.nb[cur]:
            e = m.P[n] - m.P[cur]
            l = math.hypot(*e)
            cc = (e[0] / l) * d[0] + (e[1] / l) * d[1]
            if cc > bc:
                bc, best = cc, n
        if best < (0.1 if QUIRK else 0):
            return False
        if seg[0] == 0 and seg[1] == 0:
            return True
        off = m.P[best] - bone_pos
        t = seg[0] * off[0] + seg[1] * off[1]
        px, py = off[0] - seg[0] * t, off[1] - seg[1] * t
        l = math.hypot(px, py)
        dd = (-px / l) * d[0] + (-py / l) * d[1]
        if (dd <= 0) if VIS['cmp'] == 'le' else (dd < 0):
            return True
        cur = best


def run(c, flood=True):
    m = Mesh(c)
    P = m.P
    n = len(P)
    B = c['org'][:, :2]
    nb_ = len(B)
    par = c['par']
    kids = [[j for j in range(nb_) if par[j] == i] for i in range(nb_)]
    comp = list(range(n))
    def find(x):
        while comp[x] != x:
            comp[x] = comp[comp[x]]
            x = comp[x]
        return x
    for i, j, k in m.T:
        for a, b in ((i, j), (j, k), (k, i)):
            comp[find(a)] = find(b)
    inside = [set() for _ in range(n)]
    cb = {}
    for b in range(nb_):
        for i, j, k in m.T:
            if in_tri(B[b], P[i], P[j], P[k]):
                cb.setdefault(find(i), set()).add(b)
    reach = [cb.get(find(v), set()) for v in range(n)]
    w = np.zeros((n, 4))
    bone = np.zeros(n, dtype=int)
    has = np.zeros(n, dtype=bool)
    best = np.zeros(n)
    count = [0] * nb_
    for v in range(n):
        for b in range(nb_):
            for ch in kids[b]:
                delta = B[ch] - B[b]
                ln = math.hypot(*delta)
                u = delta / ln
                dv = P[v] - B[b]
                t = u @ dv
                if t < 0 or t > ln:
                    continue
                perp = dv - u * t
                dist = math.hypot(*perp)
                if not ((BESTRULE == 'none' or best[v] == 0 or dist <= best[v]) and dist < ln * 0.35):
                    continue
                dirv = -perp / dist
                if visible(m, dirv, u, v, B[b]) and (((b in reach[v]) and (ch in reach[v])) if SEEDKEY == 'both' else ((b if SEEDKEY == 'bone' else ch) in reach[v])):
                    best[v] = dist
                    w[v] = (1, 0, 0, 0)
                    bone[v] = b
                    has[v] = True
                    count[b] += 1
                    break
    for b in range(nb_):
        if kids[b] and count[b] > 0:
            continue
        for i, j, k in m.T:
            if in_tri(B[b], P[i], P[j], P[k]):
                for x in (i, j, k):
                    w[x] = (1, 0, 0, 0)
                    bone[x] = b
                    has[x] = True
        if par[b] != -1:
            ln = math.hypot(*(B[b] - B[par[b]]))
            for v in range(n):
                dv = B[b] - P[v]
                d = math.hypot(*dv)
                if d <= ln * 0.333:
                    u = (B[b] - B[par[b]]) / ln
                    if ln <= u @ (P[v] - B[par[b]]):
                        dirv = dv / d
                        if visible(m, dirv, (0, 0), v, B[b]) and b in reach[v]:
                            w[v] = (1, 0, 0, 0)
                            bone[v] = b
                            has[v] = True
    W = np.zeros((n, 4)); BI = np.zeros((n, 4), dtype=int)
    W[:, 0] = w[:, 0]; BI[:, 0] = bone
    for use_parent, use_vis in STAGES:
        while True:
            snap_has = has.copy(); snap_bone = bone.copy()
            changed = 0
            for v in range(n):
                if has[v]:
                    continue
                bd, bb = -1.0, None
                for u in m.nb[v]:
                    if not snap_has[u]:
                        continue
                    cb_ = snap_bone[u]
                    if use_parent and par[cb_] != -1:
                        pp = B[par[cb_]]
                        ln = math.hypot(*(B[cb_] - pp))
                        uu = (B[cb_] - pp) / ln
                        if ln > uu @ (P[v] - pp):
                            continue
                    dv = B[cb_] - P[v]
                    d = math.hypot(*dv)
                    if use_vis and not visible(m, dv / d, (0, 0), v, B[cb_]):
                        continue
                    if cb_ not in reach[v]:
                        continue
                    dd = math.hypot(*(P[v] - P[u]))
                    if bd < 0 or bd > dd:
                        bd, bb = dd, cb_
                if bb is not None:
                    w[v] = (1, 0, 0, 0); bone[v] = bb; has[v] = True; changed += 1
            if not changed:
                break
    W[:, 0] = np.where(has, 1.0, 0.0)
    for v in range(n):
        BI[v, 0] = bone[v]
    diag = math.hypot(P[:, 0].max() - P[:, 0].min(), P[:, 1].max() - P[:, 1].min())
    r = diag * 0.050000001
    W0, BI0 = W.copy(), BI.copy()
    for v in range(n):
        mp = {}
        for k in range(4):
            if W0[v, k] != 0:
                mp[BI0[v, k]] = W0[v, k]
        for u in m.nb[v]:
            d = math.hypot(*(P[u] - P[v]))
            if d > r:
                continue
            for k in range(4):
                if W0[u, k] == 0:
                    continue
                b = BI0[u, k]
                dv = B[b] - P[v]
                dl = math.hypot(*dv)
                if visible(m, dv / dl, (0, 0), v, B[b]):
                    c_ = (1.0 - d / r) * W0[u, k]
                    mp[b] = mp.get(b, 0.0) + c_
        items = {}
        for b, wt in mp.items():
            items[wt] = b
        keys = sorted(items)
        while len(keys) > 4:
            keys.pop(0)
        W[v] = 0
        for idx_, key in enumerate(reversed(keys)):
            W[v, idx_] = key; BI[v, idx_] = items[key]
        sm = W[v].sum()
        if sm > 0:
            W[v] /= sm
    for v in range(n):
        if W[v].sum() > 0:
            continue
        bd, src = 3.4e38, None
        for u in range(n):
            if W[u, 0] > 0:
                d = float(((P[u] - P[v]) ** 2).sum())
                if bd > d:
                    bd, src = d, u
        if src is not None:
            W[v] = W[src]; BI[v] = BI[src]
        else:
            W[v] = (1, 0, 0, 0); BI[v] = 0
    return m, W, BI


def main():
    global QUIRK, F32
    import os
    QUIRK = os.environ.get('QUIRK', '1') == '1'
    F32 = os.environ.get('F32', '1') == '1'
    global SEEDKEY, REACH
    SEEDKEY = os.environ.get('SEEDKEY', 'child')
    REACH = os.environ.get('REACH', '1') == '1'
    for name in sys.argv[2:]:
        c = so.load(sys.argv[1] + '/' + name, name)
        m, W, BI = run(c)
        ids = c['ids']
        exact = close = 0
        for v in range(len(W)):
            mine = [(ids[BI[v, k]], W[v, k]) for k in range(4) if W[v, k] > 0]
            ref = [(int(c['si'][v][k]), c['sw'][v][k]) for k in range(4) if c['sw'][v][k] > 0]
            if len(mine) == len(ref) and all(a[0] == b[0] and abs(a[1] - b[1]) < 2e-5 for a, b in zip(mine, ref)):
                exact += 1
            elif mine[0][0] == ref[0][0]:
                close += 1
        print(name, 'vertices', len(W), 'exact', exact, 'same first bone', close)


if __name__ == '__main__':
    main()

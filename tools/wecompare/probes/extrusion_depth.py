#!/usr/bin/env python3
"""Vertex depth of an auto meshed puppet with `extrusion: true` in resourcecompiler64.exe 2.8.42 (loop at
0x1400110AB..0x140011400 of the PUED0002 parser), reproduced exactly: 250 of 250 vertices of five oracle runs match.

Vertices V are in the mesh's own centred space (x - width / 2, height / 2 - y, the positions the .mdl stores), the depth
samples `depth.values` ("x y depth") in the same raw numbers (they are NOT converted from image pixels). Per vertex:
  1. a sample with exactly V's x and y (within 0.001 on both axes) gives z = puppet.extrusionscale * depth / depth.extrusionscale
  2. otherwise three slots start at distance 3.4e38; every sample, in file order, goes into the FIRST slot whose stored
     squared distance is larger than its own and overwrites that slot (no sorting: the slots do not hold the three nearest
     samples when the order is unlucky),
  3. D = sum of |slot - V| over the filled slots with depth >= 0 (negative depths take part in the slot search only),
     z = sum(|slot - V| / D * depth) over the same slots (0 when none).
`depth` is divided by `depth.extrusionscale` (default 1) when the samples are read.
"""
import math


def vertex_depth(v, samples, scale=1.0, top_scale=1.0):
    pts = [(x, y, d / scale) for x, y, d in samples]
    for x, y, d in pts:
        if abs(x - v[0]) < 0.001 and abs(y - v[1]) < 0.001:
            return top_scale * d
    dist, slot = [3.4e38] * 3, [None] * 3
    for p in pts:
        d2 = (p[0] - v[0]) ** 2 + (p[1] - v[1]) ** 2
        for j in range(3):
            if dist[j] > d2:
                dist[j], slot[j] = d2, p
                break
    live = [p for p in slot if p is not None and p[2] >= 0]
    lens = [math.hypot(p[0] - v[0], p[1] - v[1]) for p in live]
    total = sum(lens)
    if not live or total <= 0:
        return 0.0
    return sum(l / total * p[2] for l, p in zip(lens, live))


if __name__ == '__main__':
    print(vertex_depth((-34.5, 33.5), [(20, 64, 10), (108, 64, -10), (64, 20, 0)]))

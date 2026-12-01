#!/usr/bin/env python3
"""extrusion_explicit.py [out dir]: does the real resourcecompiler64 apply `extrusion` + `depth` to a puppet that has its own
vertices and faces (what the editor's Lock Geometry writes)? Prints the z of every vertex of the compiled mesh for the plain
quad, the quad with extrusion + depth, and the same with the vertex islands of a locked mesh."""
import json
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compile_puppet import read_mesh, sh  # noqa: E402


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_extrusion_explicit'
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    y, x = np.mgrid[0:128, 0:128]
    img = np.zeros((128, 128, 4), np.uint8)
    img[(x - 64) ** 2 + (y - 64) ** 2 < 50 ** 2] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888'}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    sh('tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json')
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]
    corners = [('-32 -32 0', '0 0'), ('32 -32 0', '1 0'), ('-32 32 0', '0 1'), ('32 32 0', '1 1')]
    quad = [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '0 0 0 0', 'weights': '1 0 0 0'}
            for i, (p, u) in enumerate(corners)]
    depth = {'extrusionscale': 1.0, 'values': ['-32 -32 5', '32 -32 -3', '-32 32 2', '32 32 8']}
    base = {'vertices': quad, 'faces': [[0, 1, 2], [1, 3, 2]], 'facepriorities': [0, 0]}
    cases = {
        'plain': base,
        'extruded': dict(base, extrusion=True, extrusionscale=1.0, depth=depth),
        'depthonly': dict(base, depth=depth),
        'islands': dict(base, extrusion=True, extrusionscale=1.0, depth=depth, vertexislands=[{'id': 9}]),
    }
    for name, extra in cases.items():
        puppet = dict(texture='materials/c', material='c', bones=bones, **extra)
        src = '%s/models/%s.json' % (out, name)
        json.dump({'version': 'PUED0002', 'puppet': puppet}, open(src, 'w'))
        mdl = '%s/out/%s.mdl' % (out, name)
        if os.path.exists(mdl):
            os.unlink(mdl)
        r = sh('mdl', src, mdl)
        if not os.path.exists(mdl):
            print('%-10s FAILED %s' % (name, (r.stdout + r.stderr).strip().splitlines()[-2:]))
            continue
        v, idx = read_mesh(mdl)
        print('%-10s %d vertices, z %s' % (name, len(v), np.round(v[:, 2], 3).tolist()))


if __name__ == '__main__':
    main()

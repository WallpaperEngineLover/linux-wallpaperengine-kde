#!/usr/bin/env python3
"""Which pixels of a clipping mask does the real compiler test for a triangle? One triangle per compile, a mask with a
single dot, a record in the output (or not) says whether the triangle's UV box reached the dot (editor notes 88).

    clip_pixels.py [out dir] [case ...]
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
W, H = 64, 48


def sh(*args, **env):
    e = dict(os.environ)
    e.update(env)
    return subprocess.run([COMPILE, *args], capture_output=True, text=True, env=e)


def has_record(path):
    d = open(path, 'rb').read()
    return b'\x00m2\x00' in d


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_clip_pixels'
    only = sys.argv[2:]
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    img = np.zeros((128, 128, 4), np.uint8)
    img[16:112, 16:112] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888'}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    sh('tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json')
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]

    def run(name, dot, color, box):
        """dot (x, y) pixel; box (u0, v0, u1, v1) of the triangle"""
        mask = np.zeros((H, W, 4), np.uint8)
        mask[dot[1], dot[0]] = color
        Image.fromarray(mask, 'RGBA').save(out + '/materials/m2.png')
        u0, v0, u1, v1 = box
        pts = [('0 0 0', '%r %r' % (u0, v0)), ('64 0 0', '%r %r' % (u1, v0)), ('0 64 0', '%r %r' % (u0, v1))]
        vertices = [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '0 0 0 0', 'weights': '1 0 0 0',
                     'vertexisland': 5} for i, (p, u) in enumerate(pts)]
        puppet = dict(texture='materials/c', material='c', bones=bones, vertices=vertices, faces=[[0, 1, 2]],
                      facepriorities=[0],
                      clippingmasks=[{'id': 3, 'texture': 'm2', 'invert': False, 'hidemaskgeometry': False}],
                      vertexislands=[{'id': 5, 'clippingmaskid': 3, 'clippingmaskblendmode': 'normal'}])
        src = '%s/models/%s.json' % (out, name)
        json.dump({'version': 'PUED0002', 'puppet': puppet}, open(src, 'w'))
        mdl = '%s/out/%s.mdl' % (out, name)
        if os.path.exists(mdl):
            os.unlink(mdl)
        sh('mdl', src, mdl, WE_COMPILE_CWD_ROOT='1')
        return has_record(mdl) if os.path.exists(mdl) else None

    cx, cy = 10, 30          # the dot
    white = [255, 255, 255, 255]
    px = lambda x: (x + 0.5) / W
    py = lambda y: (y + 0.5) / H
    cases = {
        'direct': (white, (px(cx) - 0.001, py(cy) - 0.001, px(cx) + 0.001, py(cy) + 0.001)),
        'flipped': (white, (px(cx) - 0.001, 1 - py(cy) - 0.001, px(cx) + 0.001, 1 - py(cy) + 0.001)),
        'far': (white, (px(cx + 20), py(cy), px(cx + 21), py(cy + 2))),
        'red_dot': ([255, 0, 0, 255], (px(cx) - 0.001, py(cy) - 0.001, px(cx) + 0.001, py(cy) + 0.001)),
        'blue_dot': ([0, 0, 255, 255], (px(cx) - 0.001, py(cy) - 0.001, px(cx) + 0.001, py(cy) + 0.001)),
        'green_dot': ([0, 255, 0, 255], (px(cx) - 0.001, py(cy) - 0.001, px(cx) + 0.001, py(cy) + 0.001)),
        'alpha_only': ([0, 0, 0, 255], (px(cx) - 0.001, py(cy) - 0.001, px(cx) + 0.001, py(cy) + 0.001)),
        'level5': ([5, 5, 5, 255], (px(cx) - 0.001, py(cy) - 0.001, px(cx) + 0.001, py(cy) + 0.001)),
        'level6': ([6, 6, 6, 255], (px(cx) - 0.001, py(cy) - 0.001, px(cx) + 0.001, py(cy) + 0.001)),
        'left_edge': (white, (px(cx - 5), py(cy), cx / W, py(cy))),
        'right_edge': (white, ((cx + 1) / W, py(cy), px(cx + 5), py(cy))),
        'top_edge': (white, (px(cx), py(cy - 5), px(cx), cy / H)),
        'bottom_edge': (white, (px(cx), (cy + 1) / H, px(cx), py(cy + 5))),
    }
    if only and only[0] == 'ladder':
        for axis in ('xmax', 'xmin', 'ymax', 'ymin'):
            row = []
            for t in (9.0, 9.5, 9.9, 10.0, 10.1, 10.5, 10.9, 11.0, 11.1):
                d = t if axis[0] == 'x' else t + 20
                if axis == 'xmax':
                    box = (5.5 / W, py(cy), d / W, py(cy))
                elif axis == 'xmin':
                    box = (d / W, py(cy), 15.5 / W, py(cy))
                elif axis == 'ymax':
                    box = (px(cx), 25.5 / H, d / H, 25.5 / H)
                else:
                    box = (px(cx), d / H, px(cx), 35.5 / H)
                row.append('%s:%s' % (t, run('l_%s_%s' % (axis, t), (cx, cy), white, box)))
            print(axis, ' '.join(row))
        return
    for name, (color, box) in cases.items():
        if only and name not in only:
            continue
        print('%-12s %s' % (name, run(name, (cx, cy), color, box)))


if __name__ == '__main__':
    main()

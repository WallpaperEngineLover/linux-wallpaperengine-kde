#!/usr/bin/env python3
"""Compiles puppets with clipping masks with the real resourcecompiler64.exe (WE_COMPILE_CWD_ROOT=1) and with
lwe-editor-tool and compares the files byte for byte (editor notes 88).

    compare_clipping.py <lwe-editor-tool> [out dir] [variant ...]
"""
import copy
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


def main():
    tool = os.path.abspath(sys.argv[1])
    out = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else '/tmp/we_compare_clipping')
    only = sys.argv[3:]
    for sub in ('models', 'materials', 'out', 'ours'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    img = np.zeros((128, 128, 4), np.uint8)
    img[16:112, 16:112] = [200, 60, 60, 255]
    Image.fromarray(img, 'RGBA').save(out + '/materials/c.png')
    json.dump({'format': 'rgba8888'}, open(out + '/materials/c.tex-json', 'w'))
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['c'], 'blending': 'translucent'}]},
              open(out + '/materials/c.json', 'w'))
    subprocess.run([COMPILE, 'tex', out + '/materials/c.png', out + '/materials/c.tex', out + '/materials/c.tex-json'],
                   capture_output=True)
    m1 = np.zeros((64, 64, 4), np.uint8)
    m1[:32, :32] = [255, 255, 255, 255]
    Image.fromarray(m1, 'RGBA').save(out + '/materials/m1.png')
    m2 = np.zeros((40, 80, 4), np.uint8)
    m2[20:, 40:] = [9, 0, 0, 255]
    Image.fromarray(m2, 'RGBA').save(out + '/materials/m2.png')
    Image.fromarray(np.zeros((16, 16, 4), np.uint8), 'RGBA').save(out + '/materials/empty.png')

    bones = [{'name': 'root', 'id': 0, 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1},
             {'name': 'arm', 'id': 1, 'origin': '64 0 0', 'angles': '0 0 0', 'parent': 0}]
    pts = [('0 0 0', '0 0'), ('64 0 0', '1 0'), ('0 64 0', '0 1'), ('64 64 0', '1 1'), ('128 0 0', '2 0'),
           ('128 64 0', '2 1'), ('64 128 0', '1 2'), ('128 128 0', '2 2'), ('0 128 0', '0 2')]
    faces = [[0, 1, 2], [1, 3, 2], [1, 4, 3], [4, 5, 3], [2, 3, 6], [3, 7, 6], [3, 5, 7], [2, 6, 8]]

    def verts(islands, arm=()):
        res = []
        for i, (p, u) in enumerate(pts):
            v = {'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u,
                 'indices': '1 0 0 0' if i in arm else '0 0 0 0', 'weights': '1 0 0 0'}
            if islands.get(i) is not None:
                v['vertexisland'] = islands[i]
            res.append(v)
        return res

    def doc(islands, masks, vertexislands, arm=(), skinning=False, facelist=faces):
        d = {'version': 'PUED0002',
             'puppet': dict(texture='materials/c', material='c', bones=bones, vertices=verts(islands, arm),
                            faces=facelist, facepriorities=[0] * len(facelist), clippingmasks=masks,
                            vertexislands=vertexislands)}
        if skinning:
            d['skinning'] = True
        return d

    mask = lambda i, tex, **k: dict({'id': i, 'texture': tex, 'invert': False, 'hidemaskgeometry': False}, **k)
    isl = lambda i, m, blend='normal': {'id': i, 'clippingmaskid': m, 'clippingmaskblendmode': blend}
    all_ = {i: 5 for i in range(9)}
    some = {0: 5, 1: 5, 2: 5}
    variants = {
        'all_one_part': doc(all_, [mask(3, 'm1')], [isl(5, 3)]),
        'some_one_part': doc(some, [mask(3, 'm1')], [isl(5, 3)]),
        'additive': doc(some, [mask(3, 'm1')], [isl(5, 3, 'additive')]),
        'additive_caps': doc(some, [mask(3, 'm1')], [isl(5, 3, 'Additive')]),
        'invert': doc(some, [mask(3, 'm1', invert=True)], [isl(5, 3)]),
        'hide': doc(some, [mask(3, 'm1', hidemaskgeometry=True)], [isl(5, 3)]),
        'all_flags': doc(some, [mask(3, 'm1', invert=True, hidemaskgeometry=True)], [isl(5, 3, 'additive')]),
        'two_bones': doc(some, [mask(3, 'm1')], [isl(5, 3)], arm={4, 5, 7}, skinning=True),
        'two_bones_arm_island': doc({4: 5, 5: 5, 7: 5}, [mask(3, 'm1')], [isl(5, 3)], arm={4, 5, 7}, skinning=True),
        'two_islands': doc({0: 5, 1: 5, 2: 5, 7: 6, 5: 6, 4: 6}, [mask(3, 'm1'), mask(4, 'm2')],
                           [isl(5, 3), isl(6, 4)], arm={4, 5, 7}, skinning=True),
        'two_islands_one_mask': doc({0: 5, 1: 5, 2: 5, 7: 6, 5: 6, 4: 6}, [mask(3, 'm1')], [isl(5, 3), isl(6, 3)]),
        'nested': doc(all_, [mask(3, 'm1'), mask(4, 'm2')], [isl(5, 3), isl(5, 4)]),
        'two_bones_noclip': doc({}, [], [], arm={4, 5, 7}, skinning=True),
        'ub_noclip': doc({}, [], [], arm={4, 5, 7}),
        'ub_some': doc(some, [mask(3, 'm1')], [isl(5, 3)], arm={4, 5, 7}),
        'ub_arm_island': doc({4: 5, 5: 5, 7: 5}, [mask(3, 'm1')], [isl(5, 3)], arm={4, 5, 7}),
        'ub_two_islands': doc({0: 5, 1: 5, 2: 5, 7: 6, 5: 6, 4: 6}, [mask(3, 'm1'), mask(4, 'm2')],
                              [isl(5, 3), isl(6, 4)], arm={4, 5, 7}),
        'second_mask': doc(some, [mask(4, 'm2')], [isl(5, 4)]),
        'empty_mask': doc(some, [mask(3, 'empty')], [isl(5, 3)]),
        'missing_mask': doc(some, [mask(3, 'nothere')], [isl(5, 3)]),
        'unknown_mask_id': doc(some, [mask(3, 'm1')], [isl(5, 9)]),
        'island_id_zero': doc({0: 0, 1: 0}, [mask(3, 'm1')], [isl(0, 3)]),
        'no_island_vertices': doc({}, [mask(3, 'm1')], [isl(5, 3)]),
    }
    # a fan with two bones and mixed weights (hm_two of Testing/Cases/PuppetCompiler.cpp): two parts, one per leaning bone;
    # the uvs are moved into 0..1 (outside, the compiler reads before the picture)
    fan = json.load(open(HERE + '/clip_fan.json'))

    def fanned(islands, masks, vertexislands):
        d = copy.deepcopy(fan)
        for v in d['puppet']['vertices']:
            if islands.get(v['id']) is not None:
                v['vertexisland'] = islands[v['id']]
        d['puppet']['clippingmasks'] = masks
        d['puppet']['vertexislands'] = vertexislands
        return d

    variants['fan_noclip'] = fanned({}, [], [])
    variants['fan_one'] = fanned({0: 5, 1: 5, 6: 5}, [mask(3, 'm1')], [isl(5, 3)])
    variants['fan_other'] = fanned({3: 5, 4: 5}, [mask(3, 'm1')], [isl(5, 3)])
    variants['fan_all'] = fanned({i: 5 for i in range(8)}, [mask(3, 'm1')], [isl(5, 3)])
    variants['fan_center'] = fanned({7: 5}, [mask(3, 'm1')], [isl(5, 3)])
    variants['fan_two'] = fanned({0: 5, 1: 5, 6: 5, 3: 6, 4: 6}, [mask(3, 'm1'), mask(4, 'm2')], [isl(5, 3), isl(6, 4)])
    variants['fan_two_same_mask'] = fanned({0: 5, 1: 5, 6: 5, 3: 6, 4: 6}, [mask(3, 'm1')], [isl(5, 3), isl(6, 3)])
    variants['fan_m2'] = fanned({7: 5, 2: 5, 3: 5}, [mask(4, 'm2')], [isl(5, 4)])
    variants['fan_flags'] = fanned({0: 5, 1: 5, 6: 5}, [mask(3, 'm1', invert=True, hidemaskgeometry=True)],
                                   [isl(5, 3, 'additive')])
    bad = 0
    for name, d in variants.items():
        if only and name not in only:
            continue
        src = '%s/models/%s.json' % (out, name)
        json.dump(d, open(src, 'w'))
        real = '%s/out/%s.mdl' % (out, name)
        ours = '%s/ours/%s.mdl' % (out, name)
        for f in (real, ours):
            if os.path.exists(f):
                os.unlink(f)
        env = dict(os.environ, WE_COMPILE_CWD_ROOT='1')
        subprocess.run([COMPILE, 'mdl', src, real], capture_output=True, env=env)
        r = subprocess.run([tool, 'mdl', src, ours], capture_output=True, text=True)
        if not os.path.exists(real):
            print('%-22s compiler wrote nothing' % name)
            continue
        if not os.path.exists(ours):
            print('%-22s ours failed: %s' % (name, (r.stdout + r.stderr).strip()[-120:]))
            bad += 1
            continue
        a, b = open(real, 'rb').read(), open(ours, 'rb').read()
        if a == b:
            print('%-22s identical (%d bytes)' % (name, len(a)))
        else:
            first = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
            print('%-22s DIFFERENT real %d ours %d first byte %d' % (name, len(a), len(b), first))
            bad += 1
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()

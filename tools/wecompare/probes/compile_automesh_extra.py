#!/usr/bin/env python3
"""Automatic meshes with `extrusion` / `depth` and `weights` samples through the real resourcecompiler64.exe, next to lwe-editor-tool.

    compile_automesh_extra.py <work dir> <compile_automesh.py's work dir>

Takes the shapes (materials/<shape>.png, .tex) from the work dir of compile_automesh.py, writes 13 sources into <work dir>/models, the real
compiler's files into <work dir>/out and prints per case whether lwe-editor-tool's file is byte identical (all 13 are, since the bones'
capsules are fitted like the real compiler's: editor notes 80).
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool')

ROOT = {'name': 'root', 'id': 0, 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}
ARM = {'name': 'arm', 'id': 1, 'origin': '30 0 0', 'angles': '0 0 0', 'parent': 0}
W2 = [{'indices': '0 1 0 0', 'localpos': '-30 0 0', 'weights': '0.7 0.3 0 0'}, {'indices': '1 0 0 0', 'localpos': '30 0 0', 'weights': '1 0 0 0'}]
W3 = W2 + [{'indices': '1 0 0 0', 'localpos': '0 -30 0', 'weights': '0.6 0.4 0 0'}]


def cases():
    one = {'bones': [ROOT], 'subdivision': 0, 'holes': False}
    two = {'bones': [ROOT, ARM], 'subdivision': 0, 'holes': False}
    return {
        'x1_three': ('disc', dict(one, extrusion=True, depth={'values': ['-20 0 10', '40 0 -10', '0 30 0']}), {}),
        'x2_five_neg': ('disc', dict(one, subdivision=1, extrusion=True, depth={'values': ['-30 20 5', '30 20 8', '0 -40 -6', '10 10 3', '-10 -10 0']}), {}),
        'x3_scales': ('disc', dict(one, extrusion=True, extrusionscale=2.0, depth={'extrusionscale': 4, 'values': ['-34.5 -35.5 7', '0 0 12', '20 20 4']}), {}),
        'x4_noscale_exact': ('disc', dict(one, extrusion=True, depth={'values': ['-34.5 -35.5 7', '0 0 12']}), {}),
        'x5_lshape': ('lshape', {'bones': [ROOT], 'subdivision': 1, 'padding': 2, 'extrusion': True, 'depth': {'values': ['-30 0 10', '30 10 -4', '0 -20 6']}}, {}),
        'x6_off': ('disc', dict(one, extrusion=False, depth={'values': ['-20 0 10']}), {}),
        'x7_smooth': ('disc', dict(one, extrusion=True, extrusionsmoothing=3, depth={'values': ['-20 0 10', '40 0 -10']}), {}),
        'w1_two': ('disc', dict(two, weights=W2), {'skinning': True}),
        'w2_three': ('disc', dict(two, subdivision=1, weights=W3), {'skinning': True}),
        'w3_noskin': ('disc', dict(two, weights=W2), {}),
        'w4_ext': ('disc', dict(two, weights=W3, extrusion=True, depth={'values': ['-20 0 10', '40 0 -10']}), {'skinning': True}),
        'w5_skin_noweights': ('disc', dict(two), {'skinning': True}),
        'w6_unknownid': ('disc', dict(two, weights=[{'indices': '7 1 0 0', 'localpos': '0 0 0', 'weights': '0.5 0.5 0 0'}]), {'skinning': True}),
    }


def main():
    work, shapes = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
    for shape in ('disc', 'lshape'):
        for ext in ('png', 'tex', 'tex-json', 'json'):
            shutil.copy('%s/materials/%s.%s' % (shapes, shape, ext), '%s/materials/%s.%s' % (work, shape, ext))
    same = 0
    for name, (shape, puppet, top) in cases().items():
        doc = {'version': 'PUED0002', 'puppet': dict(puppet, texture='materials/' + shape, material=shape)}
        doc.update(top)
        src = '%s/models/%s.json' % (work, name)
        json.dump(doc, open(src, 'w'))
        real, mine = '%s/out/%s.mdl' % (work, name), '%s/out/%s.mine.mdl' % (work, name)
        for path in (real, mine):
            if os.path.exists(path):
                os.unlink(path)
        subprocess.run([COMPILE, 'mdl', src, real], capture_output=True)
        subprocess.run([TOOL, 'mdl', src, mine, '%s/materials/%s.png' % (work, shape)], capture_output=True)
        ok = os.path.exists(real) and os.path.exists(mine) and open(real, 'rb').read() == open(mine, 'rb').read()
        same += ok
        print('%-20s %s' % (name, 'identical' if ok else 'differs'))
    print('%d of 13 identical' % same)


if __name__ == '__main__':
    main()

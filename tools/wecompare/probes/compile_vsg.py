#!/usr/bin/env python3
"""Puppet `virtualshadowgeometry` (WE 2.9: vertices split where face ranges meet, a_PuppetShadowData = bone and
height per vertex) through the real resourcecompiler64.exe (we_compile.sh mdl) and through lwe-editor-tool: both files
have to be byte identical.

    compile_vsg.py [work dir [case name...]]

Needs materials/c.tex in the work dir's project root (made from a 64x64 png with we_compile.sh tex when missing).
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool')


def bone(i, origin, parent, priority=None, offset=None):
    out = {'id': i, 'name': 'b%d' % i, 'origin': origin, 'angles': '0 0 0', 'parent': parent}
    if priority is not None:
        out['priority'] = priority
    if offset is not None:
        out['priorityoffset'] = offset
    return out


def grid(nx, ny, w, h, owner, x0=0.0, y0=0.0, z=None):
    verts = []
    for j in range(ny + 1):
        for i in range(nx + 1):
            x = x0 + w * i / nx
            y = y0 + h * j / ny
            b = owner(x, y)
            if isinstance(b, tuple):
                idx = '%d %d 0 0' % b[:2]
                wts = '%g %g 0 0' % b[2:]
            else:
                idx = '%d 0 0 0' % b
                wts = '1 0 0 0'
            pz = 0 if z is None else z(x, y)
            verts.append({'position': '%g %g %g' % (x, y, pz), 'offset': '0 0 0',
                          'uvs': '%g %g' % (i / nx, j / ny), 'indices': idx, 'weights': wts})
    faces = []
    for j in range(ny):
        for i in range(nx):
            a = j * (nx + 1) + i
            faces.append([a, a + 1, a + nx + 1])
            faces.append([a + 1, a + nx + 2, a + nx + 1])
    return verts, faces


def merge(*parts):
    verts, faces = [], []
    for v, f in parts:
        base = len(verts)
        verts += v
        faces += [[a + base for a in t] for t in f]
    for i, v in enumerate(verts):
        v['id'] = i
    return verts, faces


def by_x(*edges):
    def owner(x, y):
        for k, e in enumerate(edges):
            if x < e:
                return k
        return len(edges)
    return owner


def case(rig, mesh, priorities=None, extra=None, top=None, virtual=True):
    verts, faces = mesh
    puppet = {'texture': 'materials/c', 'material': 'c', 'bones': rig, 'vertices': verts, 'faces': faces,
              'facepriorities': priorities(faces, verts) if priorities else [0] * len(faces)}
    if virtual:
        puppet['virtualshadowgeometry'] = True
    puppet.update(extra or {})
    src = {'version': 'PUED0003', 'skinning': True, 'puppet': puppet}
    src.update(top or {})
    return src


def islands(mesh, island, test):
    verts, faces = mesh
    for v in verts:
        x, y = (float(t) for t in v['position'].split()[:2])
        if test(x, y):
            v['vertexisland'] = island
    return verts, faces


def clipped(src, invert=False, hide=False):
    src['puppet']['clippingmasks'] = [{'id': 3, 'texture': 'm1', 'invert': invert, 'hidemaskgeometry': hide}]
    src['puppet']['vertexislands'] = [{'id': 5, 'clippingmaskid': 3, 'clippingmaskblendmode': 'normal'}]
    return src


def textured(src, w, h):
    src['puppet']['texture'] = 'materials/c%dx%d' % (w, h)
    src['_tex'] = (w, h)
    return src


ROOT = {'name': 'root', 'id': 0, 'origin': '64 64 0', 'angles': '0 0 0', 'parent': -1}
ARM = {'name': 'arm', 'id': 1, 'origin': '30 0 0', 'angles': '0 0 0', 'parent': 0}
HAND = {'name': 'hand', 'id': 2, 'origin': '0 -30 0', 'angles': '0 0 0', 'parent': 1, 'priority': 2}
W2 = [{'indices': '0 1 0 0', 'localpos': '-30 0 0', 'weights': '0.7 0.3 0 0'}, {'indices': '1 0 0 0', 'localpos': '30 0 0', 'weights': '1 0 0 0'}]
W3 = [{'indices': '0 0 0 0', 'localpos': '-30 0 0', 'weights': '1 0 0 0'}, {'indices': '1 0 0 0', 'localpos': '30 0 0', 'weights': '1 0 0 0'},
      {'indices': '2 0 0 0', 'localpos': '30 -30 0', 'weights': '1 0 0 0'}]


def automatic(shape, bones, weights, subdivision=0, virtual=True):
    puppet = {'texture': 'materials/' + shape, 'material': 'c', 'bones': bones, 'subdivision': subdivision, 'holes': False}
    if weights:
        puppet['weights'] = weights
    if virtual:
        puppet['virtualshadowgeometry'] = True
    return {'version': 'PUED0003', 'skinning': True, 'puppet': puppet, '_tex': shape}


def chain(n, step=40):
    return [bone(i, '%d 0 0' % (i * step if i == 0 else step), i - 1) for i in range(n)]


def first_corner_x(limit, value):
    return lambda faces, verts: [value if float(verts[f[0]]['position'].split()[0]) >= limit else 0 for f in faces]


CASES = {
    'two_bones': lambda: case(chain(2), merge(grid(4, 2, 128, 64, by_x(64)))),
    'three_chain': lambda: case(chain(3), merge(grid(6, 2, 192, 64, by_x(64, 128)))),
    'one_bone': lambda: case(chain(1), merge(grid(2, 2, 64, 64, by_x()))),
    'priorities_down': lambda: case(
        [bone(0, '0 0 0', -1, 2), bone(1, '40 0 0', 0, 1), bone(2, '40 0 0', 1, 0)],
        merge(grid(6, 2, 192, 64, by_x(64, 128)))),
    'branch': lambda: case(
        [bone(0, '0 0 0', -1), bone(1, '60 0 0', 0, 1), bone(2, '0 60 0', 0, 2)],
        merge(grid(4, 4, 128, 128, lambda x, y: 1 if x >= 64 and y < 64 else (2 if y >= 64 and x < 64 else 0)))),
    'face_priority': lambda: case(chain(2), merge(grid(4, 2, 128, 64, by_x(64))), first_corner_x(96, 3)),
    'face_priority_neg': lambda: case(chain(2), merge(grid(4, 2, 128, 64, by_x(64))), first_corner_x(32, -2)),
    'detached_child': lambda: case(chain(2, 70), merge(grid(2, 2, 64, 64, by_x()), grid(2, 2, 64, 64, lambda x, y: 1, 80, 0))),
    'detached_far': lambda: case(chain(2, 300), merge(grid(2, 2, 64, 64, by_x()), grid(2, 2, 64, 64, lambda x, y: 1, 200, 30))),
    'root_two_pieces': lambda: case(chain(1), merge(grid(2, 1, 64, 32, by_x()), grid(2, 1, 64, 32, by_x(), 100, 0))),
    'grandchild_detached': lambda: case(chain(3, 64), merge(grid(4, 2, 128, 64, by_x(64)), grid(2, 2, 40, 40, lambda x, y: 2, 160, 10))),
    'blended': lambda: case(chain(2), merge(grid(6, 2, 192, 64, lambda x, y: (0, 1, 1 - x / 192, x / 192)))),
    'offset_key': lambda: case(
        [bone(0, '0 0 0', -1, 0, 5), bone(1, '64 0 0', 0, 0, -7), bone(2, '64 0 0', 1, 0, 30)],
        merge(grid(6, 2, 192, 64, by_x(64, 128)))),
    'deep': lambda: case(chain(2), merge(grid(4, 2, 128, 64, by_x(64), z=lambda x, y: x / 10.0))),
    'wide_texture': lambda: case(chain(3), merge(grid(8, 2, 512, 64, by_x(170, 340)))),
    'no_skinning': lambda: case(chain(2), merge(grid(4, 2, 128, 64, by_x(64))), top={'skinning': False}),
    'blendshape': lambda: case(chain(2), merge(grid(4, 2, 128, 64, by_x(64))), extra={
        'blendshapes': [{'id': 1, 'name': 'smile', 'scriptaccess': True, 'vertices': [
            {'id': 2, 'offset': '0 10 0', 'alpha': 1.0}, {'id': 7, 'offset': '5 0 0', 'alpha': 0.5}, {'id': 0, 'offset': '1 1 0', 'alpha': 1.0}]}]}),
    'tex_100x50': lambda: textured(case(chain(2), merge(grid(4, 2, 128, 64, by_x(64)))), 100, 50),
    'tex_30x90': lambda: textured(case(chain(3), merge(grid(6, 2, 192, 64, by_x(64, 128)))), 30, 90),
    'shape_order_plain': lambda: case(chain(2), merge(grid(4, 2, 128, 64, by_x(64))), virtual=False, extra={
        'blendshapes': [
            {'id': 1, 'name': 'a', 'scriptaccess': True, 'vertices': [
                {'id': 9, 'offset': '0 3 0', 'alpha': 1.0}, {'id': 4, 'offset': '1 0 0', 'alpha': 1.0}]},
            {'id': 2, 'name': 'b', 'scriptaccess': True, 'vertices': [
                {'id': 1, 'offset': '2 2 0', 'alpha': 1.0}, {'id': 9, 'offset': '0 -1 0', 'alpha': 1.0}]}]}),
    'shape_alpha_only': lambda: case(chain(2), merge(grid(4, 2, 128, 64, by_x(64))), virtual=False, extra={
        'blendshapes': [{'id': 1, 'name': 'a', 'scriptaccess': True, 'vertices': [
            {'id': 6, 'offset': '0 0 0', 'alpha': 0.5}, {'id': 3, 'offset': '0 4 0', 'alpha': 1.0}]}]}),
    'posed': lambda: case(chain(2, 64), merge(grid(4, 2, 128, 64, by_x(64))), extra={
        'referencepose': [{'id': 1, 'alpha': 1.0, 'transform': '1 0 0 0 0 1 0 0 0 0 1 0 10 20 0 1'}]}),
    'posed_detached': lambda: case(chain(2, 70), merge(grid(2, 2, 64, 64, by_x()), grid(2, 2, 64, 64, lambda x, y: 1, 80, 0)), extra={
        'referencepose': [{'id': 1, 'alpha': 1.0, 'transform': '0.8 0.6 0 0 -0.6 0.8 0 0 0 0 1 0 -30 40 0 1'}]}),
    'clip_child': lambda: clipped(case(chain(2), islands(merge(grid(4, 2, 128, 64, by_x(64))), 5, lambda x, y: x >= 64))),
    'clip_child_hide': lambda: clipped(case(chain(2), islands(merge(grid(4, 2, 128, 64, by_x(64))), 5, lambda x, y: x >= 64)), True, True),
    'clip_detached': lambda: clipped(case(chain(3, 64), islands(merge(grid(4, 2, 128, 64, by_x(64)), grid(2, 2, 40, 40, lambda x, y: 2, 160, 10)), 5, lambda x, y: x < 64))),
    'auto_two': lambda: automatic('disc', [ROOT, ARM], W2),
    'auto_three': lambda: automatic('lshape', [ROOT, ARM, HAND], W3, 1),
    'auto_bare': lambda: automatic('disc', [ROOT, ARM], None),
    'auto_three_plain': lambda: automatic('lshape', [ROOT, ARM, HAND], W3, 1, virtual=False),
    'auto_lshape_bare': lambda: automatic('lshape', [ROOT], None, 1, virtual=False),
    'auto_lshape_sub0': lambda: automatic('lshape', [ROOT, ARM, HAND], W3, 0, virtual=False),
    'auto_lshape_root0': lambda: automatic('lshape', [dict(ROOT, origin='0 0 0'), ARM, HAND], W3, 1, virtual=False),
}


def shape_png(work, shape):
    png = os.path.join(work, shape + '.png')
    tex = os.path.join(work, 'materials', shape + '.tex')
    if not os.path.exists(tex):
        y, x = np.mgrid[0:128, 0:128]
        pixels = np.zeros((128, 128, 4), np.uint8)
        if shape == 'disc':
            inside = (x - 64) ** 2 + (y - 64) ** 2 < 50 ** 2
        else:
            inside = ((x > 20) & (x < 108) & (y > 20) & (y < 60)) | ((x > 68) & (x < 108) & (y >= 60) & (y < 110))
        pixels[inside] = [200, 120, 60, 255]
        Image.fromarray(pixels, 'RGBA').save(png)
        subprocess.run([COMPILE, 'tex', png, tex], check=True, capture_output=True)
    return png


def picture(work, size):
    if isinstance(size, str):
        return shape_png(work, size)
    w, h = size
    png = os.path.join(work, 'c%dx%d.png' % (w, h) if size != (64, 64) else 'c.png')
    tex = os.path.join(work, 'materials', os.path.basename(png)[:-4] + '.tex')
    if not os.path.exists(tex):
        Image.fromarray(np.full((h, w, 4), 255, dtype=np.uint8)).save(png)
        subprocess.run([COMPILE, 'tex', png, tex], check=True, capture_output=True)
    return png


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'vsg_work')
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
    mask = os.path.join(work, 'materials', 'm1.png')
    if not os.path.exists(mask):
        pixels = np.zeros((64, 64, 4), np.uint8)
        pixels[:, 24:] = [255, 255, 255, 255]
        Image.fromarray(pixels, 'RGBA').save(mask)
    same = 0
    only = sys.argv[2:]
    names = [n for n in CASES if not only or n in only]
    for name in names:
        src = os.path.join(work, 'models', name + '.json')
        source = CASES[name]()
        tex = source.pop('_tex', (64, 64))
        png = picture(work, tex if isinstance(tex, str) else tuple(tex))
        json.dump(source, open(src, 'w'), indent=1)
        real = os.path.join(work, 'out', name + '.mdl')
        mine = os.path.join(work, 'out', name + '.mine.mdl')
        if os.path.exists(mine):
            os.unlink(mine)
        if not os.path.exists(real) or os.environ.get('VSG_RECOMPILE'):
            subprocess.run([COMPILE, 'mdl', src, real], capture_output=True, env=dict(os.environ, WE_COMPILE_CWD_ROOT='1'))
        r = subprocess.run([TOOL, 'mdl', src, mine, png], capture_output=True, text=True)
        if not os.path.exists(real) or not os.path.exists(mine):
            print('%-20s no output (real %s, ours %s) %s' % (name, os.path.exists(real), os.path.exists(mine), r.stderr.strip()[-100:]))
            continue
        ok = open(real, 'rb').read() == open(mine, 'rb').read()
        same += ok
        print('%-20s %s' % (name, 'identical' if ok else 'DIFFERS'))
    print('%d of %d identical' % (same, len(names)))


if __name__ == '__main__':
    main()

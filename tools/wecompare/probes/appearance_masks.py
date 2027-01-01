#!/usr/bin/env python3
"""Clipping masks of a puppet (2.9) whose sources or targets belong to a drawing the appearance hides, compiled by the real
resourcecompiler64 and laid out in one scene, 4 x 3 puppets.

    appearance_masks.py make <outdir> [mesh|uv]
    appearance_masks.py read <we png> <ours png>      per puppet the area that differs

The body (orange) lies over the place all three eyes share. What clips what, row by row:
    0 body by eye 2, eye 1 shown      1 the same, eye 2 shown      2 like 0, mask geometry hidden   3 like 1, mask geometry hidden
    4 like 0 inverted                 5 like 1 inverted            6 eye 1 by the body, eye 1 shown 7 the same, eye 2 shown
    8 body by eyes 1 and 2, 1 shown   9 like 0, a clip shows eye 2 10 like 0, additive              11 like 7, additive
"""
import json
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_appearances as ca  # noqa: E402


def puppet(kind, mask, target, default=11, invert=False, hide=False, blend='normal', clip=None):
    document = ca.locked([ca.group(kind, default=default)], clip, grid=2)
    inner = document['puppet']
    for vertex in inner['vertices']:
        if vertex['vertexisland'] == 19:
            x, y, z = (float(v) for v in vertex['position'].split())
            vertex['position'] = '%g %g %g' % (x + 85, y + 30, z)
    inner['clippingmasks'] = [{'id': 1, 'texture': mask, 'invert': invert, 'hidemaskgeometry': hide}]
    island = next(i for i in inner['vertexislands'] if i['id'] == target)
    island.update(clippingmaskid=1, clippingmaskblendmode=blend)
    return document


def cases(kind):
    shown2 = [ca.clip([(0, 12)])]
    return [puppet(kind, 'eye2', 19), puppet(kind, 'eye2', 19, 12), puppet(kind, 'eye2', 19, hide=True),
            puppet(kind, 'eye2', 19, 12, hide=True), puppet(kind, 'eye2', 19, invert=True), puppet(kind, 'eye2', 19, 12, invert=True),
            puppet(kind, 'body', 20), puppet(kind, 'body', 20, 12), puppet(kind, 'eyes', 19), puppet(kind, 'eye2', 19, clip=shown2),
            puppet(kind, 'eye2', 19, blend='additive'), puppet(kind, 'body', 20, 12, blend='additive')]


def make(out, kind):
    out = os.path.abspath(out)
    work = out + '_work'
    ca.prepare(work)
    for sub in ('models', 'materials'):
        os.makedirs('%s/%s' % (out, sub), exist_ok=True)
    for name, boxes in (('eye2', ca.EYES[1:2]), ('eyes', ca.EYES[:2]), ('body', [ca.BODY])):
        mask = np.zeros((ca.H, ca.W, 4), np.uint8)
        for x, y, w, h in boxes:
            mask[y:y + h, x:x + w] = 255
        png = '%s/materials/%s.png' % (work, name)
        Image.fromarray(mask, 'RGBA').save(png)
        subprocess.run([ca.COMPILE, 'tex', png, '%s/materials/%s.tex' % (out, name), work + '/sheet.tex-json'], check=True, capture_output=True)
    shutil.copy(work + '/materials/sheet.tex', out + '/materials/sheet.tex')
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled',
                           'shader': 'genericimage4', 'textures': ['sheet']}]}, open(out + '/materials/sheet.json', 'w'))
    objects = []
    for k, document in enumerate(cases(kind)):
        source, mdl = '%s/models/m%d.json' % (work, k), '%s/models/m%d.mdl' % (out, k)
        json.dump(document, open(source, 'w'))
        done = subprocess.run([ca.COMPILE, 'mdl', source, mdl], capture_output=True, text=True,
                              env=dict(os.environ, WE_COMPILE_CWD_ROOT='1'))
        if not os.path.exists(mdl):
            sys.exit('case %d: %s' % (k, (done.stdout + done.stderr)[-400:]))
        json.dump({'material': 'materials/sheet.json', 'puppet': 'models/m%d.mdl' % k, 'width': ca.W, 'height': ca.H},
                  open('%s/models/l%d.json' % (out, k), 'w'))
        objects.append({'id': 90 + k, 'name': 'm%d' % k, 'image': 'models/l%d.json' % k, 'visible': True, 'angles': '0 0 0',
                        'origin': '%d %d 0' % (240 + 480 * (k % 4), 900 - 360 * (k // 4)), 'scale': '1.8 1.8 1', 'size': '256 128'})
        if 'animations' in document:
            objects[-1]['animationlayers'] = [{'additive': False, 'animation': 1, 'blend': 1.0, 'blendin': False, 'blendout': False,
                                               'blendtime': 0.5, 'id': 190 + k, 'name': 'a', 'rate': 1.0, 'visible': True}]
    json.dump({'version': 3, 'camera': {'center': '0 0 -1', 'eye': '0 0 0', 'up': '0 1 0'},
               'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0.1 0.1 0.1', 'bloom': False,
                           'camerafade': False, 'cameraparallax': False}, 'objects': objects}, open(out + '/scene.json', 'w'))
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'appearance masks', 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    shutil.rmtree(work)


def read(we, ours):
    a = np.asarray(Image.open(we).convert('RGB').crop((4, 30, 1924, 1088))).astype(int)
    b = np.asarray(Image.open(ours).convert('RGB').resize((1920, 1058))).astype(int)
    a, b = a[:1050, :1916], b[:1050, :1916]
    off = np.abs(a - b).max(2) > 24
    seen = lambda image: (np.abs(image - 26).max(2) > 24)
    for k in range(12):
        box = np.s_[(k // 4) * 353:(k // 4 + 1) * 353, (k % 4) * 480:(k % 4 + 1) * 480]
        print('%2d we %6d px, ours %6d px, differ %d' % (k, seen(a[box]).sum(), seen(b[box]).sum(), off[box].sum()))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else 'mesh')
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

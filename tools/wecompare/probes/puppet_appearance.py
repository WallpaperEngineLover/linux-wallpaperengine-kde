#!/usr/bin/env python3
"""WE 2.9 puppet appearances: parts of an image puppet that belong to an option of a set are drawn only while the set is
on that option. The editor makes them from an imported PSD, which the compiler needs; here a puppet of three squares
(compiled by the real resourcecompiler64) gets the records patched in: MDLV0026 tail flag 8 (wallpaper64 2.9.50
`sub_1402B6A90`: sets, owner per part) and clip block 3 (`sub_1402C3030`: choice per sample).

    puppet_appearance.py make <outdir> [--default 0|1] [--clip 0,0,1,1]
    puppet_appearance.py read <png> [--we]

White square: no owner. Red: option 0, green: option 1. `read` prints which are drawn.
"""
import json
import os
import shutil
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
COLORS = ((250, 250, 250), (230, 40, 40), (40, 210, 60))


def compile_puppet(out, clip):
    work = out + '/.compile'
    for sub in ('models', 'materials'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    img = np.zeros((128, 384, 4), np.uint8)
    for k, color in enumerate(COLORS):
        img[:, k * 128:(k + 1) * 128] = [*color, 255]
    Image.fromarray(img, 'RGBA').save(work + '/materials/puppet.png')
    json.dump({'format': 'rgba8888'}, open(work + '/materials/puppet.tex-json', 'w'))
    subprocess.run([COMPILE, 'tex', work + '/materials/puppet.png', out + '/materials/puppet.tex', work + '/materials/puppet.tex-json'],
                   check=True, stdout=subprocess.DEVNULL)
    shutil.copy(out + '/materials/puppet.tex', work + '/materials/puppet.tex')
    json.dump({'passes': [{'shader': 'genericimage4', 'textures': ['puppet'], 'blending': 'translucent'}]},
              open(work + '/materials/puppet.json', 'w'))
    bones = [{'name': 'b%d' % k, 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1 if k == 0 else 0, 'priority': k, 'id': k}
             for k in range(3)]
    vertices, faces, priorities = [], [], []
    for k in range(3):
        base = len(vertices)
        for x, y in ((0, 0), (1, 0), (0, 1), (1, 1)):
            px, py = k * 128 + 8 + x * 112, 8 + y * 112
            vertices.append({'id': len(vertices), 'position': '%d %d 0' % (px - 192, py - 64), 'offset': '0 0 0',
                             'uvs': '%g %g' % (px / 384, 1 - py / 128), 'indices': '%d 0 0 0' % k, 'weights': '1 0 0 0'})
        faces += [[base, base + 1, base + 2], [base + 1, base + 3, base + 2]]
        priorities += [k, k]
    puppet = dict(texture='materials/puppet', material='puppet', bones=bones, vertices=vertices, faces=faces, facepriorities=priorities)
    document = {'version': 'PUED0003', 'skinning': True, 'puppet': puppet}
    if clip:
        document['animations'] = [{'id': 1, 'name': 'a', 'mode': 'loop', 'fps': 2, 'length': len(clip),
                                   'bones': []}]
    json.dump(document, open(work + '/models/puppet.json', 'w'))
    done = subprocess.run([COMPILE, 'mdl', work + '/models/puppet.json', out + '/models/puppet.mdl'], capture_output=True, text=True)
    if not os.path.exists(out + '/models/puppet.mdl'):
        sys.exit(done.stdout[-800:] + done.stderr[-800:])
    shutil.rmtree(work)


def patch(path, default, clip):
    data = open(path, 'rb').read()
    skeleton = data.index(b'MDLS')
    if data[skeleton - 8:skeleton] != bytes(8):
        sys.exit('the model tail is not the empty one: ' + data[skeleton - 16:skeleton].hex())
    option = lambda k: struct.pack('<Q', 20 + k) + b'option%d\0' % k + struct.pack('<5f', 0, 0, 0, 0, 1)
    tail = struct.pack('<II', 8, 0) + struct.pack('<IQ', 1, 10) + b'set\0' + struct.pack('<IHHI', 1, default, 0, 2) + option(0) + option(1)
    tail += struct.pack('<I3I', 3, 0xFFFFFFFF, 0, 1) + struct.pack('<I', 0)
    head, rest = data[:skeleton - 8] + tail, data[skeleton:]
    if clip:
        animation = rest.index(b'MDLA')
        flags = struct.unpack_from('<I', rest, rest.index(b'loop\0', animation) + 5 + 8)[0]
        choices = list(clip) + ([] if flags & 0xC else [clip[0]])
        block = struct.pack('<IIII', 3, 1, 8 + 2 * len(choices), 1) + struct.pack('<I%dH' % len(choices), 0, *choices)
        if rest[-21:-1] != bytes(20):
            sys.exit('the clip does not end in empty counts: ' + rest[-32:].hex())
        rest = rest[:-17] + struct.pack('<I', 1) + block + rest[-13:]
    data = bytearray(head + rest)
    sections = [data.index(tag) for tag in (b'MDLS', b'MDAT', b'MDLA', b'MDLE', b'MDMP') if tag in data]
    for at, following in zip(sorted(sections), sorted(sections)[1:] + [None]):
        struct.pack_into('<I', data, at + 9, following if following is not None else len(data) - 1)
    open(path, 'wb').write(data)


def make(out, default, clip):
    out = os.path.abspath(out)
    compile_puppet(out, clip)
    patch(out + '/models/puppet.mdl', default, clip)
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled',
                           'shader': 'genericimage4', 'textures': ['puppet']}]}, open(out + '/materials/puppet.json', 'w'))
    json.dump({'material': 'materials/puppet.json', 'puppet': 'models/puppet.mdl', 'width': 384, 'height': 128},
              open(out + '/models/puppet_layer.json', 'w'))
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'puppet appearance', 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    layer = {'id': 90, 'name': 'puppet', 'image': 'models/puppet_layer.json', 'origin': '960 540 0', 'scale': '3 3 1',
             'angles': '0 0 0', 'size': '384 128', 'visible': True}
    if clip:
        layer['animationlayers'] = [{'additive': False, 'animation': 1, 'blend': 1.0, 'blendin': False, 'blendout': False,
                                     'blendtime': 0.5, 'id': 81, 'name': 'a', 'rate': 1.0, 'visible': True}]
    json.dump({'version': 3, 'camera': {'center': '0 0 -1', 'eye': '0 0 0', 'up': '0 1 0'},
               'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0.1 0.1 0.1', 'bloom': False,
                           'camerafade': False, 'cameraparallax': False}, 'objects': [layer]}, open(out + '/scene.json', 'w'), indent=1)


def read(path, we):
    image = Image.open(path).convert('RGB')
    image = image.crop((4, 30, 1924, 1088)) if we else image.resize((1920, 1058))
    a = np.asarray(image).astype(int)
    print(' '.join(name for name, x, color in zip(('white', 'red', 'green'), (576, 960, 1344), COLORS)
                   if np.abs(a[529, x] - color).max() < 60) or 'nothing')


if __name__ == '__main__':
    args = sys.argv[1:]
    value = lambda key, fallback: args[args.index(key) + 1] if key in args else fallback
    if args[:1] == ['make']:
        wanted = value('--clip', '')
        make(args[1], int(value('--default', '0')), [int(v) for v in wanted.split(',')] if wanted else [])
    elif args[:1] == ['read']:
        read(args[1], '--we' in args)
    else:
        sys.exit(__doc__)

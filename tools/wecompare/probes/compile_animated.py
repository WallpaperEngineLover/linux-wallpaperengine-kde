#!/usr/bin/env python3
"""Puppets on an animated texture (a GIF or an image sequence) through the real resourcecompiler64.exe and lwe-editor-tool, byte for byte.

    compile_animated.py <work dir> [case...]

The mesh is cut from all frames laid over each other, one frame large. The "outside" cases move a frame's rectangle over the
edge of its sheet, both sides have to refuse them. JOBS runs at a time (default 6).
"""
import json
import os
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.environ.get('LWE_EDITOR_TOOL', os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool'))
ENV = dict(os.environ, WE_PREFIX=os.environ.get('WE_PREFIX', os.path.expanduser('~/.local/share/we_live/wineprefix11')),
           WE_WINE=os.environ.get('WE_WINE', os.path.expanduser('~/.local/share/wine11/opt/wine-stable/bin/wine')))


def moving(count, size, soft=False):
    w, h = size
    out = []
    for i in range(count):
        image = Image.new('RGBA', size, (0, 0, 0, 0))
        draw = ImageDraw.Draw(image)
        x = w * (0.15 + 0.5 * i / max(1, count - 1))
        draw.ellipse((x, h * 0.2, x + w * 0.22, h * 0.6), fill=(255, 40 * i % 256, 0, 60 if soft else 255))
        draw.rectangle((w * 0.1, h * 0.7, w * 0.3 + i * 3, h * 0.85), fill=(0, 200, 30 * i % 256, 7 if soft and i == 1 else 255))
        out.append(image)
    return out


def cases():
    for size in ((96, 64), (100, 70), (64, 128)):
        for count in (2, 3, 7):
            yield 'seq_%dx%d_%d' % (*size, count), dict(size=size, count=count)
    yield 'gif', dict(size=(90, 60), count=5, gif=True)
    yield 'one_frame', dict(size=(96, 64), count=1)
    yield 'soft', dict(size=(96, 64), count=4, soft=True)
    yield 'dxt5', dict(size=(96, 64), count=4, format='dxt5')
    yield 'dxt5_soft', dict(size=(100, 70), count=5, format='dxt5', soft=True)
    yield 'bc7', dict(size=(96, 64), count=4, format='bc7')
    yield 'fine_holes', dict(size=(128, 96), count=4, puppet=dict(subdivision=2, padding=4, holes=True))
    yield 'padding', dict(size=(100, 70), count=3, puppet=dict(subdivision=1, padding=8))
    yield 'outside_right', dict(size=(96, 64), count=4, move=(2, 1000.0))
    yield 'outside_left', dict(size=(96, 64), count=4, move=(2, -1000.0))
    yield 'moved_left', dict(size=(96, 64), count=4, move=(2, -1.0))
    yield 'outside_below', dict(size=(96, 64), count=4, move=(3, 1000.0))
    yield 'edge_kept', dict(size=(96, 64), count=4, move=(2, 0.25))


def shift(tex, field, by):
    data = bytearray(open(tex, 'rb').read())
    at = data.index(b'TEXS0003\0') + 9 + 12 + 32 + field * 4
    struct.pack_into('<f', data, at, struct.unpack_from('<f', data, at)[0] + by)
    open(tex, 'wb').write(data)


def run(work, name, size, count, gif=False, soft=False, format='rgba8888', puppet=None, move=None):
    root = os.path.join(work, name)
    for sub in ('materials', 'models'):
        os.makedirs(os.path.join(root, sub), exist_ok=True)
    frames = moving(count, size, soft)
    options = {'format': format}
    if gif:
        picture = root + '/materials/sheet.gif'
        frames[0].save(picture, save_all=True, append_images=frames[1:], duration=100, loop=0, disposal=2)
    else:
        for i, frame in enumerate(frames):
            frame.save(root + '/materials/f%d.png' % i)
        picture = root + '/materials/f0.png'
        options.update(imagesequence=['f%d.png' % i for i in range(count)], frameduration=0.1)
    json.dump(options, open(root + '/options.json', 'w'))
    tex, source, real, mine = (root + end for end in ('/materials/sheet.tex', '/models/puppet.json', '/we.mdl', '/ours.mdl'))
    for path in (tex, real, mine):
        if os.path.exists(path):
            os.unlink(path)
    subprocess.run([COMPILE, 'tex', picture, tex, root + '/options.json'], env=dict(ENV, WE_COMPILE_SIBLINGS='1'), capture_output=True)
    if move:
        shift(tex, *move)
    json.dump({'passes': [{'shader': 'genericimage4', 'textures': ['sheet'], 'blending': 'translucent', 'combos': {'SPRITESHEET': 1}}]},
              open(root + '/materials/sheet.json', 'w'))
    document = {'version': 'PUED0003', 'puppet': dict({
        'texture': 'materials/sheet', 'material': 'sheet', 'subdivision': 0, 'padding': 0, 'holes': False,
        'bones': [{'name': 'root', 'id': 1, 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]}, **(puppet or {}))}
    json.dump(document, open(source, 'w'), indent=1)
    theirs = subprocess.run([COMPILE, 'mdl', source, real], env=ENV, capture_output=True, text=True)
    ours = subprocess.run([TOOL, 'mdl', source, mine, tex], capture_output=True, text=True)
    said = [' '.join((run.stdout + run.stderr).split())[-110:] for run in (theirs, ours)]
    have = [os.path.exists(path) for path in (real, mine)]
    if not any(have):
        return bool(move) and ours.returncode == 1, 'both refuse | WE: %s | ours: %s' % tuple(said)
    if not all(have):
        return False, 'WE %s (%s), ours %s (%s)' % (have[0], said[0], have[1], said[1])
    a, b = open(real, 'rb').read(), open(mine, 'rb').read()
    if a == b:
        return True, 'identical, %d bytes' % len(a)
    return False, 'DIFFERS, %d / %d bytes, first at %d' % (len(a), len(b), next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b))))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    work = os.path.abspath(sys.argv[1])
    todo = [(name, case) for name, case in cases() if not sys.argv[2:] or name in sys.argv[2:]]
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '6'))) as pool:
        results = list(pool.map(lambda entry: run(work, entry[0], **entry[1]), todo))
    for (name, _), (good, text) in zip(todo, results):
        print('%-16s %s' % (name, text))
    print('%d of %d as in WE' % (sum(good for good, _ in results), len(results)))
    sys.exit(not all(good for good, _ in results))


if __name__ == '__main__':
    main()

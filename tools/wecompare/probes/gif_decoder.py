#!/usr/bin/env python3
"""GIF textures through WE 2.9's rewritten resourceutil64 GIF decoder (sub_180003080, 2.8 was stb_image) against ours.

    gif_decoder.py make <root>                        per case a scene 9100N0 and its preset 9100N1 (open that one)
    gif_decoder.py read <frames dir | png...>         the distinct canvases shown, in order

Each case is a 16x12 GIF whose frames are held 2 s, drawn point sampled over the whole 1440x1080 middle of the scene
on a dark grey clear colour (a transparent canvas pixel shows grey). The GIF is written here byte by byte, so the
flags are exact. Palette: 0 black, 1 red, 2 green, 3 blue, 4 yellow, 5 magenta, 6 white (background index), 7 cyan.
Capture both sides every ~0.5 s; `read` keeps each distinct canvas once, so the start time does not matter.

Cases: disposal (2 restore background, 3 restore previous, a frame with transparent pixels, a 1x1 frame),
interlace (full and partial interlaced frames, every row its own colour), first (the first frame covers only part of
the canvas and has a local palette), outside (the second frame reaches past the canvas), codes (frames with and
without clear codes, a code size of 8 for 8 colours).
"""
import json
import os
import struct
import sys

import numpy as np

W, H = 16, 12
PALETTE = [(0, 0, 0), (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0), (255, 0, 255), (255, 255, 255), (0, 255, 255)]
NAMES = '.RGBYMWC'
GREY = (51, 51, 51)


def lzw(indices, min_size, clear_every=6):
    """literal codes only; the width grows when the decoder's table reaches it, a clear every `clear_every` codes"""
    clear, end = 1 << min_size, (1 << min_size) + 1
    bits = []
    state = {}

    def emit(code):
        for b in range(state['size']):
            bits.append((code >> b) & 1)

    def reset():
        state.update(size=min_size + 1, avail=end + 1, first=True)

    reset()
    emit(clear)
    since = 0
    for value in indices:
        if (clear_every and since == clear_every) or state['avail'] >= 4095:
            emit(clear)
            reset()
            since = 0
        emit(value)
        since += 1
        if state['first']:
            state['first'] = False
        else:
            state['avail'] += 1
            if state['avail'] == 1 << state['size'] and state['size'] < 12:
                state['size'] += 1
    emit(end)
    while len(bits) % 8:
        bits.append(0)
    out = bytearray(sum(bit << k for k, bit in enumerate(bits[i:i + 8])) for i in range(0, len(bits), 8))
    blocks = bytearray([min_size])
    for i in range(0, len(out), 255):
        chunk = out[i:i + 255]
        blocks += bytes([len(chunk)]) + chunk
    return bytes(blocks + b'\0')


def interlaced_rows(height):
    return [y for start, step in ((0, 8), (4, 8), (2, 4), (1, 2)) for y in range(start, height, step)]


def frame(x, y, pixels, disposal=1, transparent=None, interlace=False, delay=200, local=None, min_size=3,
          clear_every=6):
    pixels = np.asarray(pixels, np.uint8)
    h, w = pixels.shape
    packed = (disposal << 2) | (1 if transparent is not None else 0)
    out = b'\x21\xf9\x04' + struct.pack('<BHB', packed, delay, transparent or 0) + b'\0'
    flags = (0x40 if interlace else 0) | ((0x80 | 2) if local else 0)
    out += b'\x2c' + struct.pack('<HHHHB', x, y, w, h, flags)
    if local:
        out += b''.join(bytes(c) for c in local)
    rows = interlaced_rows(h) if interlace else range(h)
    out += lzw([int(v) for r in rows for v in pixels[r]], min_size, clear_every)
    return out


def gif(frames, background=6, global_palette=True):
    out = b'GIF89a' + struct.pack('<HHBBB', W, H, (0xf2 if global_palette else 0x70), background, 0)
    if global_palette:
        out += b''.join(bytes(c) for c in PALETTE)
    out += b'\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00'
    return out + b''.join(frames) + b'\x3b'


def fill(w, h, value):
    return np.full((h, w), value, np.uint8)


def cases():
    checker = np.indices((4, 6)).sum(0) % 2 * 5
    rows = np.repeat((np.arange(H) % 7 + 1)[:, None], W, 1)
    part_rows = np.repeat((np.arange(7) % 7 + 1)[::-1][:, None], 10, 1)
    yield 'disposal', gif([
        frame(0, 0, fill(W, H, 1), disposal=0),
        frame(2, 2, fill(8, 6, 2), disposal=2),
        frame(10, 4, fill(4, 4, 3), disposal=3),
        frame(0, 8, checker, disposal=1, transparent=0),
        frame(15, 11, fill(1, 1, 7), disposal=1),
    ])
    yield 'interlace', gif([
        frame(0, 0, rows, interlace=True),
        frame(3, 3, part_rows, interlace=True),
    ])
    yield 'first', gif([
        frame(4, 4, np.where(np.indices((4, 8)).sum(0) % 3 == 0, 0, 2), transparent=0,
              local=[(10, 10, 10), (40, 200, 90), (200, 40, 90), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0)]),
        frame(0, 0, fill(4, 4, 4), disposal=2),
    ], global_palette=True)
    yield 'outside', gif([
        frame(0, 0, fill(W, H, 3)),
        frame(12, 2, fill(8, 4, 4)),
        frame(0, 0, fill(4, 4, 5)),
    ])
    yield 'codes', gif([
        frame(0, 0, np.indices((H, W)).sum(0) % 8, clear_every=0),
        frame(0, 0, (np.indices((H, W))[1] // 2) % 8, min_size=8, clear_every=200),
    ])


def make(root):
    """per case a scene (id 9100N0, packed, a scenetexture property bound through an instanced model's usertextures) and
    the preset that supplies the GIF (id 9100N1): WE loads user files only that way (user_texture_cover.py)"""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from user_texture_cover import pack
    for index, (name, data) in enumerate(cases()):
        scene, preset = '%s/9100%d0' % (root, index), '%s/9100%d1' % (root, index)
        os.makedirs(scene + '/models', exist_ok=True)
        os.makedirs(scene + '/materials', exist_ok=True)
        os.makedirs(preset + '/files', exist_ok=True)
        open(preset + '/files/g.gif', 'wb').write(data)
        properties = {'tex_gif': {'type': 'scenetexture', 'value': '', 'text': 'gif', 'index': 1, 'order': 1}}
        json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'gif ' + name, 'general': {'properties': properties}},
                  open(scene + '/project.json', 'w'), indent=1)
        json.dump({'title': 'gif %s preset' % name, 'dependency': os.path.basename(scene), 'contentrating': 'Everyone',
                   'tags': [], 'visibility': 'private', 'preset': {'tex_gif': 'files/g.gif'}},
                  open(preset + '/project.json', 'w'), indent=1)
        json.dump({'instanced': True, 'material': 'materials/probe_gif.json', 'autosize': False},
                  open(scene + '/models/probe_gif.json', 'w'))
        json.dump({'passes': [{'shader': 'genericimage2', 'blending': 'translucent', 'cullmode': 'nocull',
                               'depthtest': 'disabled', 'depthwrite': 'disabled', 'combos': {'version': 2},
                               'textures': ['util/white']}]}, open(scene + '/materials/probe_gif.json', 'w'))
        instance = {'id': 100, 'textures': ['util/white'], 'usertextures': ['tex_gif']}
        json.dump({'version': 3, 'camera': {'center': '0 0 -1', 'eye': '0 0 0', 'up': '0 1 0'},
                   'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0.2 0.2 0.2',
                               'bloom': False, 'cameraparallax': False},
                   'objects': [{'id': 1, 'name': 'g', 'image': 'models/probe_gif.json', 'origin': '960 540 0',
                                'size': '1440 1080', 'color': '1 1 1', 'alpha': 1.0, 'visible': True,
                                'instance': instance}]},
                  open(scene + '/scene.json', 'w'), indent=1)
        pack(scene, ['scene.json', 'models/probe_gif.json', 'materials/probe_gif.json'])
        print(name, os.path.basename(preset))


def canvas(path):
    from PIL import Image
    img = np.asarray(Image.open(path).convert('RGB')).astype(int)
    h, w = img.shape[:2]
    out = []
    for cy in range(H):
        line = ''
        for cx in range(W):
            x = (240 + (cx + 0.5) * 90) / 1920 * w
            y = (cy + 0.5) * 90 / 1080 * h
            px = img[int(y), int(x)]
            names = [(sum((px - c) ** 2), NAMES[i]) for i, c in enumerate(PALETTE)] + [(sum((px - GREY) ** 2), '_')]
            best = min(names)
            line += best[1] if best[0] < 3000 else '?'
        out.append(line)
    return '\n'.join(out)


def read(paths):
    if len(paths) == 1 and os.path.isdir(paths[0]):
        paths = sorted(os.path.join(paths[0], f) for f in os.listdir(paths[0]) if f.endswith('.png'))
    last = None
    for p in paths:
        c = canvas(p)
        if c != last:
            print('--', os.path.basename(p))
            print(c)
            last = c


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2:])
    else:
        sys.exit(__doc__)

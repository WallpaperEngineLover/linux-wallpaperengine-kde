#!/usr/bin/env python3
"""Picture wallpapers (project type 5: the main file is a .png / .jpg) in live WE and in this engine: every alignment
mode read from the project's properties, the schemecolor bars, a picture with transparent parts, a big picture shrunk
more than twice (WE halves it in steps first) and a jpeg.

    still_image.py make <root>                 one project dir per case under <root>
    still_image.py ours <root> <engine> <out>  renders every case with this engine at WE's window size
    still_image.py read <we refs> <ours dir>   per case mean / p99 difference and where the picture sits
    still_image.py config <config.json> <root> saved preset "still" per case with its alignment values (back the
                                               file up first and put it back afterwards)

Live WE: `WE_EXTRA_ARGS="-preset still" render_we.py <root>/<case>/project.json ...` (frames in $REFS/<case>). WE
takes the alignment mode from the user's settings, never from the project file (its property table puts
`alignment` there itself), so the project values only count for alignmentposition / x / y / z.
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
# WE's client area is 1920x1058 at +4+30 of the 1920x1080 screen, so only 1916x1050 of it is seen
WINDOW = (1920, 1058)
SEEN = (1916, 1050)

# case, picture, alignment, alignmentposition, x, y, zoom, schemecolor
CASES = [
    ('still_cover', 'a.png', 0, 50, 50, 50, 100, None),
    ('still_fit', 'a.png', 1, 50, 50, 50, 100, '0.2 0.6 0.9'),
    ('still_stretch', 'a.png', 2, 50, 50, 50, 100, '0.2 0.6 0.9'),
    ('still_center', 'a.png', 3, 50, 20, 70, 100, '0.9 0.3 0.1'),
    ('still_free', 'a.png', 4, 50, 30, 60, 60, '0.1 0.1 0.1'),
    ('still_fit_pos', 'a.png', 1, 20, 50, 50, 100, '0.5 0.5 0.5'),
    ('still_cover_big', 'b.png', 0, 0, 50, 50, 100, None),
    ('still_fit_big', 'b.png', 1, 50, 50, 50, 100, '0.3 0.3 0.6'),
    ('still_jpeg', 'a.jpg', 0, 50, 50, 50, 100, None),
    ('still_noprops', 'a.png', None, None, None, None, None, None),
    # the window's own size goes through WE's plain copy, so the frame is its decoder's output
    ('still_jpeg_native', 'n.jpg', 2, 50, 50, 50, 100, None),
    ('still_jpeg_420', 'm.jpg', 2, 50, 50, 50, 100, None),
]

SCALING = {0: 'fill', 1: 'fit', 2: 'stretch', 3: 'center', 4: 'free'}


def picture_a():
    w, h = 480, 270
    x, y = np.meshgrid(np.arange(w), np.arange(h))
    img = np.zeros((h, w, 4), np.uint8)
    img[..., 0] = x * 255 // (w - 1)
    img[..., 1] = y * 255 // (h - 1)
    img[..., 2] = 96
    img[..., 3] = 255
    for cx in (60, 61, 120, 240, 241, 242, 400):
        img[:, cx, :3] = 255 if cx % 2 else 0
    checker = ((x // 4 + y // 4) % 2 == 0)
    box = (x >= 300) & (x < 380) & (y >= 30) & (y < 110)
    img[box & checker, :3] = 255
    img[box & ~checker, :3] = 0
    img[10:60, 10:20, :3] = (255, 0, 0)
    img[50:60, 10:50, :3] = (255, 0, 0)
    img[180:250, 40:140, :3] = (0, 0, 255)
    img[180:250, 40:140, 3] = 0
    img[180:250, 160:260, :3] = (255, 0, 255)
    img[180:250, 160:260, 3] = 128
    return Image.fromarray(img, 'RGBA')


def picture_b():
    w, h = 5000, 2200
    x, y = np.meshgrid(np.arange(w, dtype=np.float32), np.arange(h, dtype=np.float32))
    r2 = (x - w / 2) ** 2 + (y - h / 2) ** 2
    zone = (np.cos(r2 * (np.pi / 9000.0)) * 0.5 + 0.5) * 255
    img = np.zeros((h, w, 3), np.uint8)
    img[..., 0] = zone.astype(np.uint8)
    img[..., 1] = (x * 255 / (w - 1)).astype(np.uint8)
    img[..., 2] = ((x // 3 + y // 3) % 2 * 255).astype(np.uint8)
    img[100:600, 100:300] = (255, 255, 0)
    return Image.fromarray(img, 'RGB')


def make(root):
    os.makedirs(root, exist_ok=True)
    a, b = picture_a(), picture_b()
    for case, pic, mode, position, ax, ay, zoom, scheme in CASES:
        out = os.path.join(root, case)
        os.makedirs(out, exist_ok=True)
        if pic == 'a.png':
            a.save(out + '/a.png')
        elif pic == 'a.jpg':
            a.convert('RGB').save(out + '/a.jpg', quality=90)
        elif pic in ('n.jpg', 'm.jpg'):
            native = b.crop((1500, 500, 1500 + WINDOW[0], 500 + WINDOW[1]))
            native.save(out + '/' + pic, quality=85, subsampling=0 if pic == 'n.jpg' else 2)
        else:
            b.save(out + '/b.png')
        props = {}
        if mode is not None:
            props['alignment'] = {'order': 1, 'text': 'alignment', 'type': 'combo', 'value': mode,
                                  'options': [{'label': n, 'value': v} for v, n in SCALING.items()]}
            for order, (key, value) in enumerate((('alignmentposition', position), ('alignmentx', ax),
                                                  ('alignmenty', ay), ('alignmentz', zoom))):
                props[key] = {'order': 2 + order, 'text': key, 'type': 'slider', 'min': 0, 'max': 100, 'value': value}
        if scheme:
            props['schemecolor'] = {'order': 0, 'text': 'ui_browse_properties_scheme_color', 'type': 'color', 'value': scheme}
        json.dump({'file': pic, 'title': case, 'general': {'properties': props}}, open(out + '/project.json', 'w'), indent=1)


def add_config(path, root):
    config = json.load(open(path, encoding='utf-8-sig'))
    profile = next(k for k, v in config.items() if isinstance(v, dict) and 'general' in v and k != 'steamuser')
    presets = config[profile]['general'].setdefault('wpresets', {})
    for case, pic, mode, position, ax, ay, zoom, scheme in CASES:
        if mode is None:
            continue
        values = {'alignment': mode, 'alignmentposition': position, 'alignmentx': ax, 'alignmenty': ay, 'alignmentz': zoom}
        if scheme and os.environ.get('PRESET_SCHEME'):
            values['schemecolor'] = scheme
        entry = {'presets': [{'name': 'still', 'properties': values}]}
        for f in ('project.json', pic):
            full = os.path.abspath(os.path.join(root, case, f))
            for key in ('Z:' + full, 'Z:' + full.replace('/', '\\'), full):
                presets[key] = entry
        presets[os.path.abspath(os.path.join(root, case))] = entry
    json.dump(config, open(path, 'w'), indent='\t')
    print('profile', profile, 'keys', len(presets))


def ours(root, engine, outdir):
    os.makedirs(outdir, exist_ok=True)
    tool = os.path.join(HERE, '../../headless_render.sh')
    env = dict(os.environ, HEADLESS_RENDER_SIZE='%dx%d' % WINDOW, HEADLESS_RENDER_DELAY=os.environ.get('HEADLESS_RENDER_DELAY', '2'))
    for case, pic, mode, position, ax, ay, zoom, scheme in CASES:
        args = []
        if mode is not None:
            args = ['--scaling', SCALING[mode], '--alignment-position', str(position), '--alignment-x', str(ax),
                    '--alignment-y', str(ay), '--alignment-zoom', str(zoom)]
        png = os.path.join(outdir, case + '.png')
        if os.path.exists(png):
            os.remove(png)
        assets = os.environ.get('LWE_ASSETS_DIR', os.path.expanduser('~/.local/share/we_live/we28/assets'))
        subprocess.run(['bash', tool, engine, png, '--assets-dir', assets] + args + [os.path.join(root, case)], env=env,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        print(case, 'ok' if os.path.exists(png) else 'NO PICTURE', flush=True)


def we_frame(refs, case):
    frames = sorted(f for f in os.listdir(os.path.join(refs, case)) if f.endswith('.png'))
    im = Image.open(os.path.join(refs, case, frames[-1])).convert('RGB')
    return np.asarray(im.crop((4, 30, 4 + SEEN[0], 30 + SEEN[1]))).astype(np.int16)


def read(refs, outdir):
    for case, *_ in CASES:
        try:
            a = we_frame(refs, case)
            b = np.asarray(Image.open(os.path.join(outdir, case + '.png')).convert('RGB').crop((0, 0) + SEEN)).astype(np.int16)
        except (OSError, IndexError) as e:
            print('%-18s missing (%s)' % (case, e))
            continue
        d = np.abs(a - b).max(2)
        rows, cols = np.nonzero(d > 24)
        where = 'none' if len(rows) == 0 else 'x %d..%d y %d..%d' % (cols.min(), cols.max(), rows.min(), rows.max())
        print('%-18s mean %6.2f  p99 %5.1f  >24 %6.2f%%  (%s)  WE corner %s ours %s' % (
            case, d.mean(), np.percentile(d, 99), (d > 24).mean() * 100, where, a[5, 5], b[5, 5]))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 5 and sys.argv[1] == 'ours':
        ours(sys.argv[2], sys.argv[3], sys.argv[4])
    elif len(sys.argv) == 4 and sys.argv[1] == 'config':
        add_config(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)
        sys.exit(1)

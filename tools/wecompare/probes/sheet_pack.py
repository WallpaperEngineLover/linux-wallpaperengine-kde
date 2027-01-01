#!/usr/bin/env python3
"""Puppet Sheet packing of WE 2.9.74 (wallpaperui's character sheet packer) against ours.

    sheet_pack.py [--ours tool|proto] [--seed N] [--count N] [--keep DIR] [case ...]
    sheet_pack.py --depth <picture.png> [--keep DIR]
    sheet_pack.py --sheetdepth N [--seed N] [--keep DIR]

Each case is a set of limb pictures (random shapes, soft edges, islands, a few large ones for the coarse halo pass,
explicit pivots; some cases with the PSD import's layer offsets and reserved rectangles). A second round packs a third
of the cases again into WE's own result as a locked layout, with one picture more and one less. The real packer runs inside wallpaperui.dll under Wine through tools/wecompare/wine/sheet_driver.c
(built with MinGW); ours is `lwe-editor-tool sheetpack <request.json> <out.png>` (or with --ours proto a Python
prototype that SHEET_PACK_PROTO names, which leaves out the colour bleed). Compared: every placement (source
and destination rects, pivot and anchor uv) and the sheet's pixels (alpha everywhere, colour where alpha > 1; with
the tool every colour).

--depth runs wallpaperui's own source depth (the character sheet's source_depth, depth_anything_v2_small through
its onnxruntime.dll) and `lwe-editor-tool maps <assets> <picture> <dir> 0` (needs LWE_ONNXRUNTIME). 2026-12-22, an
864 x 864 PNG: max 4, mean 0.25 apart (ONNX Runtime 1.28 vs ours); flipped pictures agree as well, so the in-process
depth sees the picture upside down like resourcecompiler64's. Use PNG: a JPEG decodes differently.

--sheetdepth N: N random sheets (a picture split into limbs by ellipses, random depth fill masks, a synthetic source
depth written as EXR with the cv44 python) packed and given depth by wallpaperui (sub_18033CB20) and by `lwe-editor-tool
sheetdepth`. 2026-12-22: equal within 2.4e-7.
"""
import argparse
import json
import os
import random
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from we_dll import DLL, build_driver, run_driver

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = HERE + '/../../..'
TOOL = os.environ.get('LWE_EDITOR_TOOL', ROOT + '/build/output/lwe-editor-tool')
PROTO_PY = os.environ.get('CV44_PYTHON', os.path.expanduser('~/.local/share/lwe-cv44/cv44/env/bin/python'))
PROTO = os.environ.get('SHEET_PACK_PROTO', '')


def shape(rng, path, big=False):
    w = rng.randint(600, 900) if big else rng.randint(30, 360)
    h = rng.randint(600, 900) if big else rng.randint(30, 360)
    im = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    draw = ImageDraw.Draw(im)
    for _ in range(rng.randint(1, 3)):
        colour = (rng.randint(0, 255), rng.randint(0, 255), rng.randint(0, 255), rng.choice([255, 255, 200, 90]))
        x0, y0 = rng.randint(0, w // 2), rng.randint(0, h // 2)
        x1, y1 = rng.randint(x0 + 4, w), rng.randint(y0 + 4, h)
        kind = rng.choice(['ellipse', 'poly', 'rect'])
        if kind == 'ellipse':
            draw.ellipse([x0, y0, x1, y1], fill=colour)
        elif kind == 'rect':
            draw.rectangle([x0, y0, x1, y1], fill=colour)
        else:
            draw.polygon([(rng.randint(0, w - 1), rng.randint(0, h - 1)) for _ in range(rng.randint(3, 7))],
                         fill=colour)
    if rng.random() < 0.4:
        alpha = im.split()[3].filter(ImageFilter.GaussianBlur(rng.uniform(0.5, 3)))
        im.putalpha(alpha)
    if not im.split()[3].getbbox():
        draw.rectangle([0, 0, w // 2, h // 2], fill=(10, 20, 30, 255))
    im.save(path)


def make_case(rng, work, name):
    images = []
    count = rng.randint(1, 7)
    psd = rng.random() < 0.3
    for i in range(count):
        path = '%s/%s_%d.png' % (work, name, i)
        shape(rng, path, big=rng.random() < 0.12)
        item = {'id': 'sheet_body' if i == 0 else 'limb_%d' % i, 'image': path}
        if rng.random() < 0.5:
            item['pivot'] = [round(rng.random(), 4), round(rng.random(), 4)]
        if psd:
            w, h = Image.open(path).size
            x, y = rng.randint(0, 300), rng.randint(0, 300)
            item['offset'] = [x, y]
            if rng.random() < 0.5:
                item['reservation'] = [x, y, w, h]
            else:
                item['reservation'] = [x - rng.randint(0, 80), y - rng.randint(0, 80), w + rng.randint(0, 160),
                                       h + rng.randint(0, 160)]
        images.append(item)
    return {'output': '%s/%s_ours.png' % (work, name), 'images': images}


def locked_case(rng, work, name, case, answer):
    if answer.get('result') != 1 or not answer['placements']:
        return None
    images = [dict(i) for i in case['images']]
    if len(images) > 1 and rng.random() < 0.5:
        images.pop(rng.randrange(len(images)))
    path = '%s/%s_extra.png' % (work, name)
    shape(rng, path)
    images.append({'id': 'limb_extra', 'image': path})
    for i in images:
        i.pop('reservation', None)
        i.pop('offset', None)
    width, height = Image.open('%s/%s_we.png' % (work, name[:-7])).size
    return {'output': '%s/%s_ours.png' % (work, name), 'images': images,
            'locked': {'width': width, 'height': height,
                       'placements': [{'id': p['id'], 'source': p['source'], 'dest': p['dest']}
                                      for p in answer['placements']]}}


def pack_cases(work, cases):
    exe = work + '/sheet_driver.exe'
    if not os.path.exists(exe):
        build_driver(exe)
    lines = []
    for name, case in cases:
        if 'locked' in case:
            lines.append('locked %d %d' % (case['locked']['width'], case['locked']['height']))
            for p in case['locked']['placements']:
                lines.append('lp %s %s' % (p['id'], ' '.join(map(str, p['source'] + p['dest']))))
        for item in case['images']:
            pivot = ' %r %r' % tuple(item['pivot']) if 'pivot' in item else ''
            lines.append('img %s %s%s' % (item['id'], item['image'], pivot))
            if 'reservation' in item:
                lines.append('res %s' % ' '.join(map(str, item['offset'] + item['reservation'])))
        lines.append('pack %s/%s_we.png' % (work, name))
    with open(work + '/request.txt', 'w') as f:
        f.write('\n'.join(lines) + '\n')
    out = run_driver(exe, work + '/request.txt', text=True, timeout=1800).stdout
    answers = []
    current = None
    for line in out.splitlines():
        if line.startswith('result'):
            current = {'result': int(line.split()[1]), 'placements': []}
        elif line.startswith('placement') and current is not None:
            head, floats = line.split('|')
            parts = head.split()
            words = list(map(int, parts[2:18]))
            f = list(map(float, floats.split()))
            p = {'id': parts[1], 'source': words[0:4], 'dest': words[4:8]}
            if words[8] & 0xff:
                p['pivot'] = [f[1], f[2]]
            if words[11] & 0xff:
                p['anchor'] = [f[4], f[5], f[6], f[7]]
            current['placements'].append(p)
        elif line.startswith('error') and current is not None:
            current['error'] = line[6:].strip()
            answers.append(current)
            current = None
        elif line.startswith('crash'):
            answers.append({'result': 0, 'placements': [], 'error': line})
            break
    return answers


def run_ours(mode, work, name, case):
    path = '%s/%s.json' % (work, name)
    with open(path, 'w') as f:
        json.dump(case, f)
    if mode == 'proto':
        out = subprocess.run([PROTO_PY, PROTO, path], capture_output=True, text=True)
    else:
        out = subprocess.run([TOOL, 'sheetpack', path, case['output']], capture_output=True, text=True)
    if out.returncode not in (0, 1):
        return {'crashed': out.returncode}
    if out.returncode != 0:
        return {'error': (out.stderr or out.stdout).strip()[-300:]}
    return json.loads(out.stdout.strip().splitlines()[-1])


def compare(name, we, ours, work, mode):
    problems = []
    if 'crashed' in ours:
        return ['ours ended with %d' % ours['crashed']], False
    if we.get('result') != 1:
        if 'error' in ours or not ours.get('placements'):
            return ['both refuse: %s' % we.get('error')], True
        return ['WE refused (%s), ours did not' % we.get('error')], False
    if 'error' in ours:
        return ['ours failed: %s' % ours['error']], False
    theirs = {p['id']: p for p in we['placements']}
    mine = {p['id']: p for p in ours['placements']}
    if [p['id'] for p in we['placements']] != [p['id'] for p in ours['placements']]:
        problems.append('order %s vs %s' % ([p['id'] for p in we['placements']], [p['id'] for p in ours['placements']]))
    for key, p in theirs.items():
        q = mine.get(key)
        if q is None:
            problems.append('%s missing' % key)
            continue
        for field in ('source', 'dest'):
            if p[field] != q[field]:
                problems.append('%s %s %s vs %s' % (key, field, p[field], q[field]))
        for field in ('pivot', 'anchor'):
            a, b = p.get(field), q.get(field)
            if (a is None) != (b is None) or (a and max(abs(x - y) for x, y in zip(a, b)) > 1e-6):
                problems.append('%s %s %s vs %s' % (key, field, a, b))
    a = np.asarray(Image.open('%s/%s_we.png' % (work, name)).convert('RGBA')).astype(int)
    b = np.asarray(Image.open('%s/%s_ours.png' % (work, name)).convert('RGBA')).astype(int)
    if a.shape != b.shape:
        problems.append('sheet %s vs %s' % (a.shape, b.shape))
    else:
        alpha = int(np.count_nonzero(a[..., 3] != b[..., 3]))
        where = a[..., 3] > 1 if mode == 'proto' else np.ones(a.shape[:2], bool)
        colour = int(np.count_nonzero(np.any(a[..., :3] != b[..., :3], axis=2) & where))
        worst = int(np.abs(a[..., :3] - b[..., :3])[where].max()) if where.any() else 0
        if alpha or colour:
            problems.append('pixels: alpha %d, colour %d (max %d)' % (alpha, colour, worst))
    return problems, not problems


ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def depth_check(work, picture):
    # sub_180343320 finds onnxruntime.dll next to the exe and the model in ../assets/datasets
    exe = work + '/drv/bin/sheet_driver.exe'
    os.makedirs(work + '/drv/assets', exist_ok=True)
    os.makedirs(work + '/drv/bin', exist_ok=True)
    build_driver(exe)
    for link, target in ((work + '/drv/bin/onnxruntime.dll', os.path.dirname(DLL) + '/onnxruntime.dll'),
                         (work + '/drv/assets/datasets', os.path.dirname(os.path.dirname(DLL)) + '/assets/datasets')):
        if not os.path.lexists(link):
            os.symlink(target, link)
    with open(work + '/depth.txt', 'w') as f:
        f.write('depth %s %s/we_depth.png 0\n' % (os.path.abspath(picture), work))
        f.write('depth %s %s/we_depth.exr 1\n' % (os.path.abspath(picture), work))
    run_driver(exe, work + '/depth.txt', timeout=900)
    subprocess.run([TOOL, 'maps', ASSETS, picture, work + '/ours', '0'], check=True, capture_output=True)
    a = np.asarray(Image.open(work + '/we_depth.png').convert('L')).astype(int)
    b = np.asarray(Image.open(work + '/ours/depth.png').convert('L')).astype(int)
    d = np.abs(a - b)
    print('depth: max %d, mean %.3f, over 2: %d of %d' % (d.max(), d.mean(), int((d > 2).sum()), d.size))
    subprocess.run([TOOL, 'depthfield', ASSETS, picture, work + '/ours_depth.exr'], check=True, capture_output=True)
    check = subprocess.run([PROTO_PY, '-c', 'import sys,cv2,numpy as np; a=cv2.imread(sys.argv[1],-1); '
                            'b=cv2.imread(sys.argv[2],-1); d=np.abs(a-b); print(float(d.max()), float(d.mean()))',
                            work + '/we_depth.exr', work + '/ours_depth.exr'],
                           env=dict(os.environ, OPENCV_IO_ENABLE_OPENEXR='1'), capture_output=True, text=True)
    print('float depth (source_depth.exr): max, mean', check.stdout.strip() or check.stderr.strip()[-200:])
    return 0 if d.max() <= 8 else 1


SDEPTH_HELPER = r'''
import sys, numpy as np, cv2
w, h, seed, path, raw = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], sys.argv[5]
r = np.random.RandomState(seed)
y, x = np.mgrid[0:h, 0:w].astype(np.float32)
d = np.zeros((h, w), np.float32)
for _ in range(4):
    cx, cy, s = r.uniform(0, w), r.uniform(0, h), r.uniform(20, 120)
    d += np.exp(-((x - cx) ** 2 + (y - cy) ** 2) / (2 * s * s)).astype(np.float32) * np.float32(r.uniform(0.2, 1))
d = ((d - d.min()) / (d.max() - d.min())).astype(np.float32)
cv2.imwrite(path, d)
cv2.imread(path, -1).astype(np.float32).tofile(raw)
'''


def sheet_depth_check(work, count, rng):
    exe = work + '/sheet_driver.exe'
    build_driver(exe)
    with open(work + '/sdepth_helper.py', 'w') as f:
        f.write(SDEPTH_HELPER)
    cases, lines = [], []
    for n in range(count):
        name = 'sd%02d' % n
        w, h = rng.randint(120, 420), rng.randint(120, 420)
        base = Image.new('RGBA', (w, h))
        px = base.load()
        for yy in range(h):
            for xx in range(w):
                px[xx, yy] = ((xx * 7 + n * 31) % 256, (yy * 5) % 256, (xx * yy) % 256, 255)
        src = '%s/%s_src.png' % (work, name)
        base.save(src)
        env = dict(os.environ, OPENCV_IO_ENABLE_OPENEXR='1')
        subprocess.run([PROTO_PY, work + '/sdepth_helper.py', str(w), str(h), str(n), '%s/%s_depth.exr' % (work, name),
                        '%s/%s_depth.f32' % (work, name)], env=env, check=True)
        rest = Image.new('L', (w, h), 255 if rng.random() < 0.7 else 0)
        if rest.getpixel((0, 0)) == 0:
            ImageDraw.Draw(rest).ellipse([w * 0.05, h * 0.05, w * 0.95, h * 0.95], fill=255)
        images = []
        for k in range(rng.randint(1, 3)):
            m = Image.new('L', (w, h), 0)
            x0, y0 = rng.randint(0, w // 2), rng.randint(0, h // 2)
            ImageDraw.Draw(m).ellipse([x0, y0, x0 + rng.randint(20, w // 2), y0 + rng.randint(20, h // 2)], fill=255)
            limb = base.copy()
            limb.putalpha(m)
            path = '%s/%s_limb%d.png' % (work, name, k)
            limb.save(path)
            images.append({'id': 'limb_%d' % (k + 1), 'image': path, 'fills': []})
            if rng.random() < 0.5:
                rest.paste(0, mask=m)
        body = base.copy()
        body.putalpha(rest)
        path = '%s/%s_body.png' % (work, name)
        body.save(path)
        fills = []
        for k in range(rng.randint(0, 2)):
            f = Image.new('RGBA', (w, h), (255, 255, 255, 0))
            x0, y0 = rng.randint(0, w - 30), rng.randint(0, h - 30)
            ImageDraw.Draw(f).ellipse([x0, y0, x0 + rng.randint(10, 120), y0 + rng.randint(10, 120)],
                                      fill=(255, 255, 255, rng.choice([255, 120, 30])))
            fp = '%s/%s_fill%d.png' % (work, name, k)
            f.save(fp)
            fills.append(fp)
        images.insert(0, {'id': 'sheet_body', 'image': path, 'fills': fills})
        if not rest.getbbox():
            images.pop(0)
        for item in images:
            lines.append('img %s %s' % (item['id'], item['image']))
            for fp in item['fills']:
                lines.append('fill %s' % fp)
        lines.append('pack %s/%s_sheet.png' % (work, name))
        lines.append('sdepth %s %s/%s_depth.exr %s/%s_sheet.png %s/%s_we.exr' % (src, work, name, work, name, work, name))
        cases.append((name, src, images))
    with open(work + '/request.txt', 'w') as f:
        f.write('\n'.join(lines) + '\n')
    out = run_driver(exe, work + '/request.txt', text=True, timeout=1800).stdout
    blocks = out.split('result ')[1:]
    same = 0
    for (name, src, images), block in zip(cases, blocks):
        placements = []
        for line in block.splitlines():
            if line.startswith('placement'):
                parts = line.split('|')[0].split()
                words = list(map(int, parts[2:10]))
                placements.append({'id': parts[1], 'source': words[0:4], 'dest': words[4:8]})
        ok_we = 'sdepth 1' in block
        req = {'src': src, 'sourcedepth': '%s/%s_depth.f32' % (work, name), 'sheet': '%s/%s_sheet.png' % (work, name),
               'out': '%s/%s_ours.f32' % (work, name), 'images': images, 'placements': placements}
        with open('%s/%s.json' % (work, name), 'w') as f:
            json.dump(req, f)
        mine = subprocess.run([TOOL, 'sheetdepth', '%s/%s.json' % (work, name)], capture_output=True, text=True)
        if not ok_we or mine.returncode != 0:
            ok = (not ok_we) and mine.returncode == 1
            print('%s %s WE %s, ours %s' % (name, 'same' if ok else 'DIFF', ok_we, mine.stderr.strip()))
            same += ok
            continue
        check = subprocess.run([PROTO_PY, '-c', 'import sys,cv2,numpy as np; a=cv2.imread(sys.argv[1],-1); '
                                'b=np.fromfile(sys.argv[2],np.float32).reshape(a.shape); print(float(np.abs(a-b).max()))',
                                '%s/%s_we.exr' % (work, name), '%s/%s_ours.f32' % (work, name)],
                               env=dict(os.environ, OPENCV_IO_ENABLE_OPENEXR='1'), capture_output=True, text=True)
        worst = float(check.stdout.strip() or 'nan')
        ok = worst <= 1e-5
        same += ok
        print('%s %s max %.3g' % (name, 'same' if ok else 'DIFF', worst))
    print('%d of %d equal (%s)' % (same, len(cases), work))
    return 0 if same == len(cases) else 1


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--ours', choices=['tool', 'proto'], default='tool')
    parser.add_argument('--seed', type=int, default=1)
    parser.add_argument('--count', type=int, default=12)
    parser.add_argument('--keep')
    parser.add_argument('--depth')
    parser.add_argument('--sheetdepth', type=int)
    parser.add_argument('cases', nargs='*')
    args = parser.parse_args()
    if args.ours == 'proto' and not PROTO:
        parser.error('SHEET_PACK_PROTO names no prototype')

    work = args.keep or tempfile.mkdtemp(prefix='sheet_pack_')
    os.makedirs(work, exist_ok=True)
    if args.depth:
        return depth_check(work, args.depth)
    if args.sheetdepth:
        return sheet_depth_check(work, args.sheetdepth, random.Random(args.seed))
    rng = random.Random(args.seed)
    cases = [('case%02d' % i, make_case(rng, work, 'case%02d' % i)) for i in range(args.count)]
    if args.cases:
        cases = [c for c in cases if c[0] in args.cases]
    answers = pack_cases(work, cases)
    again = []
    for (name, case), we in zip(cases, answers):
        if rng.random() < 0.34:
            made = locked_case(rng, work, name + '_locked', case, we)
            if made:
                again.append((name + '_locked', made))
    if again:
        answers = answers[:len(cases)] + pack_cases(work, again)
        cases = cases + again
    same = 0
    for (name, case), we in zip(cases, answers):
        ours = run_ours(args.ours, work, name, case)
        problems, ok = compare(name, we, ours, work, args.ours)
        same += ok
        print('%s %s %s' % (name, 'same' if ok else 'DIFF', '; '.join(problems)))
    if len(answers) < len(cases):
        print('driver stopped after %d cases' % len(answers))
    print('%d of %d equal (%s)' % (same, len(cases), work))
    return 0 if same == len(cases) else 1


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""The triangles the quick effects lay over a depth map: wallpaperui.dll 2.9 under Wine against lwe-editor-tool, number for number.

    ground_mesh.py <work dir> [pictures] [first seed]

Every random picture goes through the mesh of rain and snow, the one the fog starts from, the whole script text of rain and
snow and the finished ground of the fog. The fog's relief picture comes from a second random picture on top of that ground;
its red has to be equal, its green (chains of float filters) may be one step off. As a control each answer is also held against the next picture's, which has to differ.
WE's steps inside the fog are left next to its answers as <seed>.fog.1 and up (see wine/ground_driver.c).
"""
import math
import os
import re
import struct
import subprocess
import sys

import numpy as np
from PIL import Image, ImageFilter

from we_dll import windows

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.environ.get('LWE_EDITOR_TOOL', os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool'))
LIVE = os.path.expanduser('~/.local/share/we_live')
DLL = os.environ.get('WE_UI_DLL', os.path.join(LIVE, 'we29', 'bin', 'wallpaperui.dll'))
WINE = os.environ.get('WE_WINE', os.path.expanduser('~/.local/share/wine11/opt/wine-stable/bin/wine'))
CC = os.environ.get('MINGW_CC', os.path.expanduser('~/.local/share/mingw-root/usr/bin/x86_64-w64-mingw32-gcc'))
KINDS = ('curtain', 'sheet', 'weather', 'fog')
SMALL_STEPS = 0.002


def depth(seed):
    r = np.random.default_rng(seed)
    w, h = (int(r.integers(600, 1500)), int(r.integers(400, 900))) if seed % 5 == 0 else (int(r.integers(8, 500)), int(r.integers(8, 400)))
    y, x = np.mgrid[0:h, 0:w].astype(float)
    u, v = x / w, y / h
    made = (v * 255, np.where(v > .4, 40 + (v - .4) * 300, 10), 60 + 80 * v + 30 * np.sin(u * 9),
            30 + v * 120 + 15 * np.sin(u * 20) * np.cos(v * 13), np.where(v > .5, (v - .5) * 400, 0), 128 * np.ones((h, w)))[seed % 6]
    for _ in range(int(r.integers(0, 7))):
        cx, cy, rx, ry, far = r.random(), r.random(), r.uniform(.03, .3), r.uniform(.03, .4), r.uniform(0, 255)
        inside = ((u - cx) / rx) ** 2 + ((v - cy) / ry) ** 2 < 1 if r.random() < .5 else (abs(u - cx) < rx) & (abs(v - cy) < ry)
        made = np.where(inside, far + r.uniform(-60, 60) * (u - cx), made)
    if r.random() < .3:
        made = made + r.normal(0, r.uniform(.5, 6), made.shape)
    return np.clip(made, 0, 255).astype(np.uint8)


def wallpaper(seed, w, h):
    r = np.random.default_rng(seed)
    y, x = np.mgrid[0:h, 0:w].astype(float)
    waves = np.zeros((h, w))
    for _ in range(5):
        turn, often = r.uniform(0, np.pi), r.uniform(.01, .5)
        waves += r.uniform(10, 40) * np.sin((x * np.cos(turn) + y * np.sin(turn)) * often + r.uniform(0, 6))
    noise = Image.fromarray((r.random((h, w)) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(float(r.uniform(.5, 6))))
    noise = np.asarray(noise).astype(float) - 127
    made = [r.uniform(60, 190) + waves * r.uniform(.4, 1.2) + noise * r.uniform(.5, 5) for _ in range(3)]
    return np.clip(np.stack(made, -1), 0, 255).astype(np.uint8)


def numbers(path):
    """the lists of WE's answer as {name: [numbers]}"""
    lists, name = {}, None
    for line in open(path):
        if line[0].isalpha():
            name = line.split()[0]
            lists[name] = []
        else:
            lists[name] += map(float, line.split())
    return lists


def script_lists(path):
    return {name: [float(number) for number in text.split(',') if number]
            for name, text in re.findall(r'const (\w+) = \[(.*?)\];', open(path).read())}


def single(values):
    return [struct.unpack('f', struct.pack('f', value))[0] for value in values]


def answers(work, seed, kind):
    we, ours = f'{work}/{seed}.{kind}', f'{work}/{seed}.{kind}.ours'
    if kind != 'fog':
        return open(we).read(), open(ours).read()
    a, b = numbers(we), script_lists(ours)
    return ((a['samples'], a['triangles'], a['slivers'], single(a['away'])),
            (b['samples'], b['triangles'], b['sliverFaces'], single(b['edgeDistances'])))


def relief(work, seeds):
    failed = compared = exact = control = 0
    worst = []
    for seed in seeds:
        pair = [f'{work}/{seed}.relief.png', f'{work}/{seed}.relief.ours.png']
        there = [os.path.exists(name) for name in pair]
        if not all(there):
            failed += there[0] != there[1]
            continue
        we, ours = (np.asarray(Image.open(name)).astype(int) for name in pair)
        off = np.abs(we - ours)
        compared += 1
        exact += open(pair[0], 'rb').read() == open(pair[1], 'rb').read()
        control += (np.abs(np.roll(ours, 9, 0) - we)[..., :2].reshape(-1, 2).max(0) > 1).all()
        worst.append((off[..., 1] > 0).mean())
        if off[..., 0].any() or off.max() > 1 or worst[-1] > SMALL_STEPS:
            failed += 1
            print(f'  {seed}: red off by {off[..., 0].max()}, green by {off[..., 1].max()}, {worst[-1]:.5f} of it')
    print(f'relief: {compared - failed} of {compared} the same ({exact} files byte for byte, at most {max(worst, default=0):.5f} of the green one '
          f'step off), {control} differ when moved')
    return failed or not compared or control < compared


def main():
    work, count = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 60
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
    seeds = range(first, first + count)
    os.makedirs(work, exist_ok=True)
    driver = f'{work}/ground_driver.exe'
    subprocess.run([CC, '-O1', '-o', driver, os.path.join(HERE, '..', 'wine', 'ground_driver.c')], check=True)

    requests, ours = [], []
    for seed in seeds:
        picture = depth(seed)
        h, w = picture.shape
        base = f'{work}/{seed}'
        rgba = np.stack([picture] * 3 + [np.full_like(picture, 255)], -1)
        rgba.tofile(base + '.raw')
        Image.fromarray(rgba).save(base + '.png')
        lens = h * 0.5 / math.tan(50.0 * (math.pi / 180.0) * 0.5)
        requests += [f'mesh {windows(base)}.raw {w} {h} 8 2048 0 {windows(base)}.curtain',
                     f'weather {windows(base)}.png {windows(base)}.weather',
                     f'mesh {windows(base)}.raw {w} {h} 1 8192 1 {windows(base)}.sheet',
                     f'fog {w} {h} {lens!r} {windows(base)}.fog',
                     f'relief {windows(base)}.png {w} {h} {windows(base)}.wallpaper.png {windows(base)}.relief.png']
        Image.fromarray(wallpaper(seed, w, h)).convert('RGBA').save(base + '.wallpaper.png')
        ours += [base + '.png', 'relief', base + '.wallpaper.png', '1', base + '.relief.ours.png']
        for kind, arguments in zip(KINDS, (('8', '2048', '0'), ('1', '8192', '1'), ('8', '0', '0'), ('fog', f'{w}x{h}', '1'))):
            ours += [base + '.png', *arguments, f'{base}.{kind}.ours']
    open(f'{work}/requests.txt', 'w').write('\n'.join(requests) + '\n')

    env = dict(os.environ, WINEDEBUG='-all', WINEPREFIX=os.environ.get('WE_PREFIX', os.path.join(LIVE, 'wineprefix11')))
    env.pop('DISPLAY', None)
    subprocess.run([WINE, driver, windows(DLL), windows(f'{work}/requests.txt')], env=env, check=True, stdout=subprocess.DEVNULL)
    subprocess.run([TOOL, 'groundmesh', *ours], check=True)

    failed = False
    for kind in KINDS:
        pairs = [answers(work, seed, kind) for seed in seeds]
        differ = [seed for seed, (a, b) in zip(seeds, pairs) if a != b]
        control = sum(pairs[i][0] != pairs[(i + 1) % count][1] for i in range(count))
        empty = sum(not a[1] for a, _ in pairs) if kind == 'fog' else 0
        print(f'{kind}: {count - len(differ)} of {count} identical, {control} differ from the next picture'
              + (f', {empty} without ground' if empty else '') + (f'; different: {differ[:20]}' if differ else ''))
        failed = failed or bool(differ) or control < count // 2
    return relief(work, seeds) or failed


if __name__ == '__main__':
    sys.exit(main())

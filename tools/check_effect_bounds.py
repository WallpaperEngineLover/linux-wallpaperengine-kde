#!/usr/bin/env python3
"""Renders scenes with and without --effect-bounds at the same fixed moments and compares the frames.

--effect-bounds only skips pixels a pass leaves alone, so the two frames have to match. Differences of one level on
a few pixels are the pass' own float rounding (the plain run resamples every untouched pixel on every pass).

Usage: tools/check_effect_bounds.py [--binary B] [--size WxH] [--frames 40,130] [--timestep 0.05] item_dir [item_dir ...]
Exit status 1 when a frame differs by more than --max-diff levels on more than --max-pixels pixels.
"""
import argparse
import os
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def render(binary, scene, frame, args, out, extra):
    env = dict(os.environ, LWE_FIXED_TIMESTEP=str(args.timestep), LWE_HEADLESS_CURSOR='0.49792,0.51796',
               PULSE_SERVER='unix:/nonexistent-pulse', HEADLESS_RENDER_SIZE=args.size, HEADLESS_RENDER_DELAY=str(frame),
               HEADLESS_RENDER_TIMEOUT='120')
    subprocess.run([ROOT + '/tools/headless_render.sh', binary, out, '--assets-dir', ASSETS, '--fps', '30', '--msaa', 'x2', '--silent',
                    *extra, scene], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
    if not os.path.exists(out):
        raise RuntimeError('no screenshot for %s frame %d %s' % (scene, frame, extra))
    return np.asarray(Image.open(out).convert('RGBA')).astype(int)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--binary', default=ROOT + '/build/output/linux-wallpaperengine')
    parser.add_argument('--size', default='1920x1080')
    parser.add_argument('--frames', default='40,130')
    parser.add_argument('--timestep', type=float, default=0.05)
    parser.add_argument('--max-diff', type=int, default=1)
    parser.add_argument('--max-pixels', type=float, default=0.0005, help='share of the pixels allowed above --max-diff')
    parser.add_argument('items', nargs='+')
    args = parser.parse_args()
    work = tempfile.mkdtemp(prefix='lwe-bounds-')
    failed = 0

    for item in args.items:
        for frame in [int(f) for f in args.frames.split(',')]:
            name = os.path.basename(item.rstrip('/'))
            plain = render(args.binary, item, frame, args, '%s/%s_%d_plain.png' % (work, name, frame), [])
            bounded = render(args.binary, item, frame, args, '%s/%s_%d_bounded.png' % (work, name, frame), ['--effect-bounds'])
            diff = np.abs(plain - bounded).max(axis=2)
            over = float((diff > args.max_diff).mean())
            ok = over <= args.max_pixels
            failed += not ok
            print('%-12s frame %-4d max %3d  differing %.5f  above %d: %.5f  %s' % (
                name, frame, diff.max(), float((diff > 0).mean()), args.max_diff, over, 'ok' if ok else 'FAIL'))

    print('renders in', work)
    sys.exit(1 if failed else 0)


main()

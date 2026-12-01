#!/usr/bin/env python3
"""Judges the WE-authored scenes of scene_dirs_sweep.sh (particle element, preset and effect previews) without trusting the whole frame difference.

    assets_review.py <sweep dir> [--render]

Particle previews are random fields: two engines never match pixel for pixel and the best time of phase_scan.py is the earliest frame
with the fewest particles. So ours is rendered once at 4.5 s (the time WE's frames are taken, `--render` makes `<sweep dir>/at4s/<scene>.png`
with render_ours.sh, 15 fps, 68 frames: the rig's WE runs at about 15 fps and drag, vortex, turbulence and attraction scale their step
by the frame time) and compared with WE's five frames by

  nearest   the whole frame difference to the closest WE frame (an exact scene is under 1.5)
  coverage  the share of pixels that differ from the background colour by more than 30, ours against the smallest and largest of WE's frames
  colour    the mean colour of the pixels that differ from the background, ours against the mean of WE's frames

A scene is `exact` under 1.5, `statistical` when its coverage is within 0.75 of WE's smallest to 1.25 of WE's largest and the colour is
within 25 levels, else `review` (look at the pair, `<sweep dir>/ps*/<scene>.png`).
"""
import glob
import os
import subprocess
import sys

import numpy as np
from PIL import Image

REFS = os.environ.get('REFS', os.path.expanduser('~/.local/share/we_live/refs_sweep'))


def frame(path, we):
    image = Image.open(path).convert('RGB')
    image = image.crop((4, 30, 1920, 1080)) if we else image.crop((0, 0, 1916, 1050))
    return np.asarray(image).astype(float)


def foreground(image, background):
    return np.abs(image - background).max(2) > 30


def main():
    out = os.path.abspath(sys.argv[1])
    names = sorted(os.path.basename(p) for p in glob.glob(out + '/scenes/*'))
    if '--render' in sys.argv:
        here = os.path.dirname(os.path.abspath(__file__))
        env = dict(os.environ, FPS='15', DELAY='68', JOBS='2', LWE_WORKSHOP_DIR=out + '/scenes')
        subprocess.run([here + '/../render_ours.sh', out + '/at4s'] + names, env=env, stdout=subprocess.DEVNULL, check=False)
    rows = []
    for name in names:
        ours_path = out + '/at4s/%s.png' % name
        shots = sorted(glob.glob('%s/%s/f*.png' % (REFS, name)))
        if not os.path.exists(ours_path) or not shots:
            rows.append((name, 'missing', 0, 0, 0, 0, 0))
            continue
        ours = frame(ours_path, False)
        theirs = [frame(s, True) for s in shots]
        nearest = min(float(np.abs(ours - t).mean()) for t in theirs)
        background = np.median(theirs[0].reshape(-1, 3), axis=0)
        cover = [foreground(t, background).mean() for t in theirs]
        ours_cover = foreground(ours, background).mean()
        mask = foreground(ours, background)
        ours_colour = ours[mask].mean(0) if mask.any() else background
        we_colour = np.mean([t[foreground(t, background)].mean(0) if foreground(t, background).any() else background for t in theirs], axis=0)
        colour_gap = float(np.abs(ours_colour - we_colour).max())
        if nearest < 1.5:
            verdict = 'exact'
        elif min(cover) * 0.75 - 0.002 <= ours_cover <= max(cover) * 1.25 + 0.002 and colour_gap < 25:
            verdict = 'statistical'
        else:
            verdict = 'review'
        rows.append((name, verdict, nearest, ours_cover, min(cover), max(cover), colour_gap))
    for row in sorted(rows, key=lambda r: ('review', 'missing', 'statistical', 'exact').index(r[1])):
        print('%-12s %-60s nearest %6.2f  coverage ours %.3f WE %.3f..%.3f  colour gap %5.1f' % (row[1], row[0], row[2], row[3], row[4], row[5], row[6]))
    counts = {v: sum(1 for r in rows if r[1] == v) for v in ('exact', 'statistical', 'review', 'missing')}
    print(counts)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Where a particle is in live WE against ours, per cell of a particle_ops.py scene.

    particles_fit.py <WE frames dir> <ours series dir> [--set2]

WE's five frames are 0, 1.1, 2.3, 3.4 and 4.5 s apart (their file names) and start about 4 s after the load. The series dir is
render_series.sh output at 1/15 s (frame N = N / 15 s). For every cell the brightest point of each WE frame is compared with ours at
the start frame t0 that fits the cell best (the same t0 for the five frames), printed as the rms distance in pixels with both
position lists. Cells that do not move are compared as they stand. A cell whose rms stays above a few pixels differs.
"""
import glob
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'probes'))
import particle_ops as P  # noqa: E402

KX, KY = 1916 / 1920, 1050 / 1080


def position(image, cell):
    x, y = P.centre(cell)
    box = (max(0, int((x - 190) * KX)), max(0, int((1080 - y - 140) * KY)), int((x + 190) * KX), int((1080 - y + 140) * KY))
    grey = image[box[1]:box[3], box[0]:box[2]].astype(float).mean(2)
    row, column = np.unravel_index(np.argmax(grey), grey.shape)
    return column + box[0], row + box[1], grey.max()


def main():
    cells = P.CELLS2 if '--set2' in sys.argv else P.CELLS
    names = sorted(glob.glob(os.path.join(sys.argv[1], 'f*.png')))[:5]
    secs = [float(os.path.basename(n).split('_')[1][:-4]) for n in names]
    we = [np.asarray(Image.open(n).convert('RGB').crop((4, 30, 1920, 1080)).resize((1916, 1050))) for n in names]
    ours = {int(os.path.basename(f)[1:-4]): np.asarray(Image.open(f).convert('RGB').crop((0, 0, 1916, 1050)))
            for f in glob.glob(os.path.join(sys.argv[2], 'f*.png'))}
    starts = range(min(ours), max(ours) - int(15 * secs[-1]))
    track = {c: {f: position(ours[f], c) for f in ours} for c in range(len(cells))}
    for cell, (label, _) in enumerate(cells):
        wep = [position(w, cell) for w in we]
        best = None
        for t0 in starts:
            frames = [int(round(t0 + 15 * (s - secs[0]))) for s in secs]
            if not all(f in ours for f in frames):
                continue
            mine = [track[cell][f] for f in frames]
            rms = float(np.sqrt(np.mean([(a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 for a, b in zip(wep, mine)])))
            if best is None or rms < best[0]:
                best = (rms, t0, mine)
        print('%2d %-26s rms %6.1f px at t0 %s | WE %s | ours %s' % (
            cell, label, best[0] if best else -1, best[1] if best else '-', [(int(p[0]), int(p[1])) for p in wep],
            [(int(p[0]), int(p[1])) for p in best[2]] if best else ''))


if __name__ == '__main__':
    main()

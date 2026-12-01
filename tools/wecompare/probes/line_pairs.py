#!/usr/bin/env python3
"""Stack the text lines of an api_cases.py render from live WE and from this engine, WE line above ours, so a difference
shows at a glance.

    line_pairs.py <we frame png> <ours png> <out prefix> [lines per image] [--stacks]

Lines are found by rows that hold bright pixels (a case whose text wraps takes two lines in both pictures); the WE frame is
cropped by its window border first (4 px left, 30 px top). When the two pictures wrap a text differently (or with --stacks)
the lines of each picture are written as separate stacks, `<prefix>_we_N.png` and `<prefix>_ours_N.png`, because pairing by
index would shift.
"""
import sys

import numpy as np
from PIL import Image


def find_lines(im, width=1500):
    bright = np.asarray(im.convert('L'))[:, :width] > 128
    inked = bright.sum(1) > 0
    found, start = [], None
    for y, on in enumerate(inked):
        if on and start is None:
            start = y
        elif not on and start is not None:
            found.append((start, y))
            start = None
    merged = []
    for lo, hi in found:
        if merged and lo - merged[-1][1] < 8:
            merged[-1] = (merged[-1][0], hi)
        else:
            merged.append((lo, hi))
    return [m for m in merged if m[1] - m[0] > 8]


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    we = Image.open(sys.argv[1]).convert('RGB')
    we = we.crop((4, 30, we.width, we.height))
    ours = Image.open(sys.argv[2]).convert('RGB')
    args = [a for a in sys.argv if not a.startswith('--')]
    per = int(args[4]) if len(args) > 4 else 13
    lw, lo = find_lines(we), find_lines(ours)
    print('lines: we %d, ours %d' % (len(lw), len(lo)))
    rows = []
    for k in range(max(len(lw), len(lo))):
        for im, lines in ((we, lw), (ours, lo)):
            if k < len(lines):
                rows.append(im.crop((0, lines[k][0] - 2, 1500, lines[k][1] + 2)))
    if len(lw) != len(lo) or '--stacks' in sys.argv:
        # a text wraps differently in the two engines, so pair by index would shift every later line: write the two
        # pictures' lines as separate stacks instead
        for name, im, lines in (('we', we, lw), ('ours', ours, lo)):
            for part in range(0, len(lines), per * 2):
                chunk = [im.crop((0, lo_ - 2, 1500, hi_ + 2)) for lo_, hi_ in lines[part:part + per * 2]]
                out = Image.new('RGB', (1500, sum(r.height + 2 for r in chunk)), (60, 0, 0))
                y = 0
                for r in chunk:
                    out.paste(r, (0, y))
                    y += r.height + 2
                out.save('%s_%s_%d.png' % (sys.argv[3], name, part // (per * 2)))
        return
    step = per * 2
    for part in range(0, len(rows), step):
        chunk = rows[part:part + step]
        out = Image.new('RGB', (1500, sum(r.height + 2 for r in chunk)), (60, 0, 0))
        y = 0
        for r in chunk:
            out.paste(r, (0, y))
            y += r.height + 2
        out.save('%s_%d.png' % (sys.argv[3], part // step))


if __name__ == '__main__':
    main()

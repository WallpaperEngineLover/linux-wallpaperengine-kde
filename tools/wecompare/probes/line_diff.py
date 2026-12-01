#!/usr/bin/env python3
"""Compare the text lines of an api_cases.py render from live WE and from this engine and print which lines differ.

    line_diff.py <we frame png> <ours png> [--write <out prefix>]

Lines are found like line_pairs.py does; a line differs when the ink of the two pictures disagrees on more than a few
pixels. With --write the differing lines go into <prefix>_<n>.png (WE above ours), a different line count is reported and
nothing is compared then (use line_pairs.py --stacks).
"""
import sys

import numpy as np
from PIL import Image

from line_pairs import find_lines


def near(mask, r=2):
    # ink within r pixels: the two engines place glyph edges a pixel or so apart
    out = mask.copy()
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            out |= np.roll(np.roll(mask, dy, 0), dx, 1)
    return out


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    we = Image.open(sys.argv[1]).convert('RGB')
    we = we.crop((4, 30, we.width, we.height))
    ours = Image.open(sys.argv[2]).convert('RGB')
    lw, lo = find_lines(we), find_lines(ours)
    if len(lw) != len(lo):
        print('line count differs: we %d, ours %d' % (len(lw), len(lo)))
        return 1
    prefix = sys.argv[sys.argv.index('--write') + 1] if '--write' in sys.argv else None
    bad = 0
    for k, ((a0, a1), (b0, b1)) in enumerate(zip(lw, lo)):
        h = max(a1 - a0, b1 - b0) + 4
        ca = np.asarray(we.convert('L').crop((0, a0 - 2, 1500, a0 - 2 + h))) > 128
        cb = np.asarray(ours.convert('L').crop((0, b0 - 2, 1500, b0 - 2 + h))) > 128
        diff = int((ca & ~near(cb)).sum() + (cb & ~near(ca)).sum())
        if diff > 25:
            bad += 1
            print('line %02d differs (%d px)' % (k, diff))
            if prefix:
                out = Image.new('RGB', (1500, 2 * h + 2), (60, 0, 0))
                out.paste(we.crop((0, a0 - 2, 1500, a0 - 2 + h)), (0, 0))
                out.paste(ours.crop((0, b0 - 2, 1500, b0 - 2 + h)), (0, h + 2))
                out.save('%s_%02d.png' % (prefix, k))
    print('%d lines, %d differ' % (len(lw), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""transition_compare.py <work dir> <out.png> <id>...  - live WE's playlist transitions (VM samples) above ours

<work dir>/vm/t<id>: screen_sampler.py output of one run (the old wallpaper shown at about 35 s, the switch after a minute),
<work dir>/ours_<ab|ba>_<p>/effect<id>.ppm: tools/check_we_transitions.sh dumps (bottom up rows) for p 0.25, 0.5, 0.75, from
scene a to b and from b to a. Which wallpaper WE showed first differs per run, the probe pixel (scene a's red, scene b's
yellow) picks the direction. The three VM frames are taken at a quarter, half and three quarters of the window in which the
picture differs from both ends by more than 3 %, a transition whose picture only changes in part of its progress (drip,
black hole, bricks) therefore looks ahead in ours: compare shapes and direction, and time with an old picture fraction
curve when it matters.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw


def main():
    work, out, ids = sys.argv[1], sys.argv[2], sys.argv[3:]
    rows = []
    for tid in ids:
        d = os.path.join(work, 'vm', 't%s' % tid)
        times = {int(k): float(t) for k, t in (line.split() for line in open(os.path.join(d, 'times.txt')))}
        frames = sorted(times)
        load = lambda i: np.asarray(Image.open(os.path.join(d, '%05d.png' % i)).convert('RGB'), np.float32)
        first = min(frames, key=lambda i: abs(times[i] - 35))
        old, new = load(first), load(frames[-1])
        probe = old[60, 20]
        order = 'ba' if probe[0] > 200 and probe[1] > 180 else 'ab'
        total = max(1e-6, np.abs(old - new).mean())
        moving = [i for i in frames if times[i] > 40 and np.abs(load(i) - old).mean() / total > 0.03
                  and np.abs(load(i) - new).mean() / total > 0.03]
        if not moving:
            print(tid, 'no transition seen')
            continue
        start, end = times[moving[0]], times[moving[-1]]
        picks = [min(frames, key=lambda i: abs(times[i] - (start + p * (end - start)))) for p in (0.25, 0.5, 0.75)]
        ours = [Image.open(os.path.join(work, 'ours_%s_%s' % (order, p), 'effect%s.ppm' % tid)).convert('RGB')
                .transpose(Image.FLIP_TOP_BOTTOM).resize((320, 200)) for p in ('0.25', '0.5', '0.75')]
        rows.append((tid, order, [Image.open(os.path.join(d, '%05d.png' % i)).convert('RGB') for i in picks], ours))
        print('%s %s visible %.1f s, frames %s' % (tid, order, end - start, picks))
    img = Image.new('RGB', (3 * 330 + 50, max(1, len(rows)) * 420), (40, 40, 40))
    draw = ImageDraw.Draw(img)
    for r, (tid, order, vm, ours) in enumerate(rows):
        for c in range(3):
            img.paste(vm[c], (50 + c * 330, r * 420))
            img.paste(ours[c], (50 + c * 330, r * 420 + 205))
        draw.text((2, r * 420 + 90), 'WE %s\n%s' % (tid, order), fill=(255, 255, 255))
        draw.text((2, r * 420 + 295), 'ours\n%s' % tid, fill=(255, 255, 255))
    img.save(out)


if __name__ == '__main__':
    main()

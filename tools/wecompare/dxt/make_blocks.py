#!/usr/bin/env python3
"""make_blocks.py <resourcecompiler64.exe> <out dir> <count> [seed]: random 64 x 64 pictures and what the original's block encoder (run in
emu.py) makes of them as dxt1 / dxt3 / dxt5 / bc7: <case>.rgba and <case>.<format>.blocks, the input of the DxtEncoder test."""
import os
import random
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'probes'))
import emu  # noqa: E402
from dxt_oracle import cases  # noqa: E402


def main():
    image = emu.Image(sys.argv[1])
    out, count = sys.argv[2], int(sys.argv[3])
    rng = random.Random(int(sys.argv[4]) if len(sys.argv) > 4 else 99)
    os.makedirs(out, exist_ok=True)
    for name, picture in cases(count, rng):
        rgba = np.ascontiguousarray(picture).tobytes()
        open(os.path.join(out, name + '.rgba'), 'wb').write(rgba)
        for fmt in ('dxt1', 'dxt3', 'dxt5', 'bc7'):
            # the BC7 codec keeps worker threads and state per instance: every picture gets a fresh one
            result, blocks = emu.compress(emu.Image(sys.argv[1]) if fmt == 'bc7' else image, rgba, 64, 64, fmt)
            open(os.path.join(out, name + '.' + fmt + '.blocks'), 'wb').write(blocks)


if __name__ == '__main__':
    main()

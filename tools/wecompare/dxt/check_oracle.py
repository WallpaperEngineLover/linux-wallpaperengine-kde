#!/usr/bin/env python3
"""check_oracle.py <resourcecompiler64.exe> <dir from probes/dxt_oracle.py>: the x86 emulation of emu.py against the compiler's own files."""
import glob
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import emu  # noqa: E402
from PIL import Image  # noqa: E402

image = emu.Image(sys.argv[1])
bad = total = 0
for png in sorted(glob.glob(os.path.join(sys.argv[2], 'c*.png'))):
    picture = Image.open(png).convert('RGBA')
    for fmt in ('dxt1', 'dxt3', 'dxt5'):
        real = png[:-4] + '.' + fmt + '.blocks'
        if not os.path.exists(real):
            continue
        result, blocks = emu.compress(image, picture.tobytes(), 64, 64, fmt)
        total += 1
        if blocks != open(real, 'rb').read():
            bad += 1
            print('DIFFERS', png, fmt)
print('%d of %d identical' % (total - bad, total))

#!/usr/bin/env python3
"""Flags the renders of a `regress.py run` that need a look.

    scan_renders.py <run dir>

For every `<id>/shot.png` and `<id>/log.txt` of the run: prints the items with a flat frame (mean standard deviation under 4, a scene that
draws nothing or a black one) or with an engine log line about an error, an exception, a failure or a missing file (sandbox noise such
as PulseAudio, Mesa, libEGL, vaapi and hevc demuxer lines is left out). A flat or failing item is not a bug by itself: compare it with
live WE (tools/wecompare) before changing anything, WE fails on some shaders too (1568648985, 3557068717) and under Wine it draws
video textures wrong.
"""
import os
import re
import sys

from PIL import Image, ImageStat

NOISE = re.compile(r'amdgpu|MESA|libEGL|ALSA|libcuda|CUDA|vaapi|vulkan|hwaccel|Puppet draw|radv|font |createLayer failed|PulseAudio|hevc|ao/jack|ALSOFT', re.I)
INTEREST = re.compile(r'error|exception|failed|cannot|unsupported|not supported|falling back|missing', re.I)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = sys.argv[1]
    ids = sorted((x for x in os.listdir(folder) if x.isdigit()), key=int)
    flagged = 0
    for item in ids:
        try:
            image = Image.open('%s/%s/shot.png' % (folder, item)).convert('RGB')
        except Exception:
            print(item, 'NO SHOT')
            flagged += 1
            continue
        deviation = sum(ImageStat.Stat(image).stddev) / 3
        lines = {}
        for line in open('%s/%s/log.txt' % (folder, item), errors='replace'):
            if INTEREST.search(line) and not NOISE.search(line):
                lines[line.strip()[:170]] = 1
        if deviation < 4 or lines:
            flagged += 1
            print(item, 'FLAT' if deviation < 4 else '', round(deviation, 1))
            for line in list(lines)[:4]:
                print('    ', line)
    print('checked', len(ids), 'flagged', flagged)


if __name__ == '__main__':
    main()

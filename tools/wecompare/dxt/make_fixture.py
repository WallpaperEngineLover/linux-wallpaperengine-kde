#!/usr/bin/env python3
"""make_fixture.py <dir from make_blocks.py> <count>: prints C++ rows `{ pixels (16 words), dxt1 (8 bytes), dxt3 (16), dxt5 (16) }` for
src/WallpaperEngine/Testing/Cases/DxtEncoder.cpp: blocks picked evenly from the pictures of the directory."""
import glob
import os
import sys

directory, count = sys.argv[1], int(sys.argv[2])
rows = []
for rgba_path in sorted(glob.glob(os.path.join(directory, 'c*.rgba'))):
    rgba = open(rgba_path, 'rb').read()
    blocks = {f: open(rgba_path[:-5] + '.' + f + '.blocks', 'rb').read() for f in ('dxt1', 'dxt3', 'dxt5')}
    for n in range(256):
        bx, by = n % 16, n // 16
        words = []
        for i in range(16):
            o = ((by * 4 + i // 4) * 64 + bx * 4 + i % 4) * 4
            r, g, b, a = rgba[o:o + 4]
            words.append(a << 24 | r << 16 | g << 8 | b)
        rows.append((words, blocks['dxt1'][n * 8:n * 8 + 8], blocks['dxt3'][n * 16:n * 16 + 16], blocks['dxt5'][n * 16:n * 16 + 16]))
step = max(1, len(rows) // count)
for words, d1, d3, d5 in rows[::step][:count]:
    print('    { { %s },\n      "%s", "%s", "%s" },' % (', '.join('0x%08x' % w for w in words), d1.hex(), d3.hex(), d5.hex()))

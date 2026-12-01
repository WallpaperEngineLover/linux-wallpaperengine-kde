#!/usr/bin/env python3
"""make_fixture_bc7.py <dir from make_blocks.py> <count> [<blocks that need the original's qsort order: "case:block" ...>]: prints C++ rows
`{ pixels (64 hex bytes, RGBA), block (16 hex bytes) }` for src/WallpaperEngine/Testing/Cases/Bc7Encoder.cpp: the listed blocks, then blocks
picked evenly from the pictures of the directory."""
import glob
import os
import sys

directory, count = sys.argv[1], int(sys.argv[2])
picked = [tuple(item.split(':')) for item in sys.argv[3:]]
rows = []
for rgba_path in sorted(glob.glob(os.path.join(directory, 'c*.rgba'))):
    name = os.path.basename(rgba_path)[:-5]
    rgba = open(rgba_path, 'rb').read()
    blocks = open(rgba_path[:-5] + '.bc7.blocks', 'rb').read()
    for n in range(256):
        bx, by = n % 16, n // 16
        pixels = b''.join(rgba[((by * 4 + i // 4) * 64 + bx * 4 + i % 4) * 4:][:4] for i in range(16))
        rows.append((name, n, pixels, blocks[n * 16:n * 16 + 16]))
chosen = [row for row in rows if (row[0], str(row[1])) in picked]
step = max(1, len(rows) // count)
for row in rows[::step][:count]:
    if row not in chosen:
        chosen.append(row)
for name, n, pixels, block in chosen:
    print('    { "%s",\n      "%s" },' % (pixels.hex(), block.hex()))

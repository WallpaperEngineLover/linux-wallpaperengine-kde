#!/usr/bin/env python3
"""Compares two folders of pictures by file name (tools/editor_pictures.sh before and after a change).
usage: tools/compare_pictures.py <folder a> <folder b> [--ignore name,name]     exit code 1 when a picture differs or is missing

Two runs of the same build differ in add_asset_gallery (engine drawn thumbnails), the Log tab (main_select*_bottom1: times),
new (a date) and particle (live preview): pass them to --ignore when only the widget builders are in question."""
import sys
from pathlib import Path
from PIL import Image, ImageChops

first, second = Path(sys.argv[1]), Path(sys.argv[2])
ignored = set(sys.argv[sys.argv.index('--ignore') + 1].split(',')) if '--ignore' in sys.argv else set()
names = sorted({p.name for p in first.glob('*.png')} | {p.name for p in second.glob('*.png')})
bad = 0

if not names:
    sys.exit(f'no pictures in {first} and {second}')

for name in names:
    if name in ignored or name.removesuffix('.png') in ignored:
        continue

    a, b = first / name, second / name

    if not a.exists() or not b.exists():
        print(f'missing: {name}')
        bad += 1
        continue

    x, y = Image.open(a).convert('RGB'), Image.open(b).convert('RGB')

    if x.size != y.size:
        print(f'size differs: {name} {x.size} {y.size}')
        bad += 1
        continue

    box = ImageChops.difference(x, y).getbbox()

    if box is not None:
        print(f'differs: {name} in {box}')
        bad += 1

print(f'{len(names)} pictures, {bad} differ')
sys.exit(1 if bad else 0)

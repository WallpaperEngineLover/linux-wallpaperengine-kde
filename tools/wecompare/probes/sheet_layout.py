#!/usr/bin/env python3
"""Sprite sheet grid of resourcecompiler64.exe 2.8.42 (`sub_140063150`) for N frames of w x h pixels.

The compiler fills whole sheets of (8192 // w) columns x (8192 // h) rows first; the remaining frames R get the grid
found here: columns are tried from round(sqrt(R)) - 1 + 1 upwards (c = v % maxCols + 1), rows = ceil(R / c) must fit
in 8192 // h, the waste is c - R % c (0 when it divides) and the first candidate with the least waste wins, a
zero waste candidate ends the search. `python3 sheet_layout.py` checks the rule against 15 grids measured with the real
compiler (compile_matrix-style runs with `imagesequence`, frames 30x20, 20x30, 40x40).
"""
import math

LIMIT = 0x2000
MEASURED = {2: (1, 2), 3: (3, 1), 4: (2, 2), 5: (5, 1), 6: (2, 3), 7: (7, 1), 8: (4, 2), 9: (3, 3), 10: (5, 2),
            12: (3, 4), 14: (7, 2), 15: (5, 3), 16: (4, 4), 18: (6, 3), 20: (4, 5)}


def remainder_grid(count, w, h):
    max_cols, max_rows = LIMIT // w, LIMIT // h
    start = int(math.floor(math.sqrt(count) + 0.5) - 1.0)
    v = start if start > 0 else 0
    best, cols, rows = 2 ** 31 - 1, max_cols, 0
    for k in range(max_cols):
        c = (v + k) % max_cols + 1
        rem = count % c
        r = (rem != 0) + count // c
        if r > max_rows:
            continue
        waste = c - rem if rem else 0
        if waste < best:
            cols, rows = c, r
            if waste == 0:
                break
            best = waste
    return cols, rows


def layout(count, w, h):
    per_sheet = (LIMIT // w) * (LIMIT // h)
    sheets, rest = divmod(count, per_sheet)
    return sheets, (remainder_grid(rest, w, h) if rest else None)


if __name__ == '__main__':
    bad = [(n, remainder_grid(n, 30, 20), g) for n, g in MEASURED.items() if remainder_grid(n, 30, 20) != g]
    print('mismatches against the measured grids:', bad or 'none')

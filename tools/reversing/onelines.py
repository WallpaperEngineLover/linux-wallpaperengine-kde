#!/usr/bin/env python3
"""One line per function out of a monolithic dec_all.c, for reading many small functions quickly.

    onelines.py <ida db dir> <status regex> <min size> <max size> <skip> <count> <width>

Takes the functions of <db>/classify/functions.tsv whose status matches the regex (full match) and whose size
is in [min, max), drops the local variable declarations, collapses whitespace and prints the first <width>
characters of each body. The last line is the number of matching functions.
"""
import csv
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decfn import load

DECL = re.compile(r'\n\s+[A-Za-z_][\w \*\[\]]*? \**[A-Za-z_]\w*(\[\d+\])?;\s*(//[^\n]*)?')


def main():
    if len(sys.argv) != 8:
        sys.exit(__doc__)
    base, status = sys.argv[1:3]
    lo, hi, skip, count, width = map(int, sys.argv[3:8])
    with open(os.path.join(base, 'classify', 'functions.tsv')) as f:
        rows = [r for r in csv.reader(f, delimiter='\t')
                if r[0] != 'ea' and re.fullmatch(status, r[3]) and lo <= int(r[1]) < hi]
    dec = os.path.join(base, 'dec_all.c')
    if not os.path.exists(dec):
        dec = os.path.join(base, 'dec_app.c')
    funcs = load(dec)
    short = {'__fastcall ': '', '__int64': 'i64', 'unsigned ': 'u'}
    for r in rows[skip:skip + count]:
        body = DECL.sub('', '\n'.join(funcs.get(r[0].lower().lstrip('0'), ['<none>'])))
        body = re.sub(r'__fastcall |__int64|unsigned |\s+', lambda m: short.get(m.group(0), ' '), body)
        print(r[0], r[1], body[:width])
    print(len(rows))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Batches of functions for a reading pass: cleaned body on one line plus what the table already knows about the callees.

    readbatch.py <ida db dir> <status regex> <min size> <max size> <skip> <count> [width] [-e ea,ea,...]

Takes the functions of <db>/classify/functions.tsv whose status matches the regex (full match) and whose size is in
[min, max), sorted by address. The body goes through readfn.py's cleanup (local declarations, std::string free blocks and
reset lines dropped), whitespace collapsed, cut at <width> characters (default 1200). Under each body the callees that
the table has a note for are listed with the first words of that note, so a function can be read without opening each
helper. `-e` reads the given addresses instead of a status range.
"""
import csv
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decfn import load
from readfn import clean

CALL = re.compile(r'\bsub_([0-9A-F]{9})\b')


def main():
    args = sys.argv[1:]
    eas = None
    if '-e' in args:
        i = args.index('-e')
        eas = [e.lower().replace('sub_', '') for e in args[i + 1].split(',')]
        args = args[:i] + args[i + 2:]
    if len(args) < 6 and eas is None:
        sys.exit(__doc__)
    base = args[0]
    with open(os.path.join(base, 'classify', 'functions.tsv')) as f:
        table = {r['ea'].lower(): r for r in csv.DictReader(f, delimiter='\t')}
    if eas is None:
        status = args[1]
        lo, hi, skip, count = map(int, args[2:6])
        width = int(args[6]) if len(args) > 6 else 1200
        rows = sorted((r for r in table.values() if re.fullmatch(status, r['status']) and lo <= int(r['size']) < hi),
                      key=lambda r: int(r['ea'], 16))
        rows = rows[skip:skip + count]
        total = sum(1 for r in table.values() if re.fullmatch(status, r['status']) and lo <= int(r['size']) < hi)
    else:
        width = int(args[1]) if len(args) > 1 else 4000
        rows = [table[e] for e in eas if e in table]
        total = len(rows)
    dec = os.path.join(base, 'dec_all.c')
    funcs = load(dec)
    for r in rows:
        body = funcs.get(r['ea'].lower().lstrip('0'), ['<none>'])
        text = ' '.join(l.strip() for l in clean(body))
        text = re.sub(r'__fastcall |__int64|unsigned ', lambda m: {'__fastcall ': '', '__int64': 'i64', 'unsigned ': 'u'}[m.group(0)], text)
        print('### %s %s %s' % (r['ea'], r['size'], r['status']))
        print(text[:width])
        seen = []
        for m in CALL.finditer(text):
            callee = m.group(1).lower()
            if callee in seen or callee == r['ea'].lower():
                continue
            seen.append(callee)
            info = table.get(callee)
            if info and info['notes'] and not info['status'].startswith(('irrelevant:stl', 'trivial')):
                print('   %s [%s] %s' % (callee, info['status'], info['notes'][:110]))
    print('# %d matching' % total)


if __name__ == '__main__':
    main()

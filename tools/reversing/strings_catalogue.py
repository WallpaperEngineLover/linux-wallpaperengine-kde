#!/usr/bin/env python3
"""String sets per function of a monolithic dec_all.c, for the functions of a given status. Prints one block per
function (address, size, status, the distinct string literals, imported names) and can relabel the functions
that have strings.

    strings_catalogue.py <ida db dir> <status regex> [--mark <new status> <note>]
"""
import csv
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decfn import load

LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')
SKIP = ('json_value.cpp', 'Failed to allocate string value', 'Json::Value', 'unordered_map/set too long', 'string too long', 'vector too long', 'invalid string position')


def main():
    base, status = sys.argv[1:3]
    mark = sys.argv[4:6] if len(sys.argv) > 4 and sys.argv[3] == '--mark' else None
    path = os.path.join(base, 'classify', 'functions.tsv')
    rows = list(csv.reader(open(path), delimiter='\t'))
    idx = {int(r[0], 16): r for r in rows if r[0] != 'ea'}
    imports = {}
    for line in open(os.path.join(base, 'classify', 'features.jsonl')):
        d = json.loads(line)
        imports[d['ea']] = d['imports']
    funcs = load(os.path.join(base, 'dec_all.c'))
    hit = 0
    for ea in sorted(idx):
        r = idx[ea]
        if not re.fullmatch(status, r[3]):
            continue
        body = '\n'.join(funcs.get('%x' % ea, []))
        strs = []
        for m in LIT.finditer(body):
            t = m.group(1)
            if t and t not in strs and not any(s in t for s in SKIP):
                strs.append(t)
        if not strs and not imports.get(ea):
            continue
        hit += 1
        print('## %x (%s bytes, %s)' % (ea, r[1], r[3]))
        print('  strings: %s' % strs[:40])
        if imports.get(ea):
            print('  imports: %s' % imports[ea][:12])
        if mark:
            while len(r) < 6:
                r.append('')
            r[3], r[5] = mark
    sys.stderr.write('%d functions with strings or imports\n' % hit)
    if mark:
        csv.writer(open(path, 'w'), delimiter='\t', lineterminator='\n').writerows(rows)


main()

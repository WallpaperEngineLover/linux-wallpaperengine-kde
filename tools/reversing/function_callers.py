#!/usr/bin/env python3
"""Walks up the callers of a function until one has string literals, to say where code without strings belongs.

    function_callers.py <ida db dir> <ea>...

Needs <db>/classify/features.jsonl and functions.tsv. For each address prints its size and status and up to three
levels of callers with their status and first strings (the walk stops at a caller that has strings).
"""
import collections
import csv
import json
import os
import sys


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    base = os.path.join(sys.argv[1], 'classify')
    feat, callers = {}, collections.defaultdict(list)
    with open(os.path.join(base, 'features.jsonl')) as f:
        for line in f:
            d = json.loads(line)
            feat[d['ea']] = d
            for c in d['callees']:
                callers[c].append(d['ea'])
    with open(os.path.join(base, 'functions.tsv')) as f:
        table = {int(r[0], 16): r for r in csv.reader(f, delimiter='\t') if r[0] != 'ea'}

    def label(ea):
        row, d = table.get(ea), feat.get(ea, {})
        return '%x %d %s [%s]' % (ea, d.get('size', 0), row[3] if row else '?', ';'.join(d.get('strings', [])[:3])[:90])

    def up(ea, depth, seen):
        if depth == 0:
            return
        for c in callers.get(ea, [])[:6]:
            if c in seen:
                continue
            seen.add(c)
            print('  ' * (4 - depth) + '<-', label(c))
            if not feat.get(c, {}).get('strings'):
                up(c, depth - 1, seen)

    for a in sys.argv[2:]:
        ea = int(a, 16)
        print(label(ea))
        up(ea, 3, set())


if __name__ == '__main__':
    main()

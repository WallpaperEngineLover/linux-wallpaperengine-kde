#!/usr/bin/env python3
"""Compact view of decompiled functions for the orphan reading pass.

    skim_function.py <ea>... [-n lines] [-d dec_all dir] [-t functions.tsv]

Drops the local variable declarations, prints the first lines of the body and the callers and callees that
functions.tsv already knows (status, our_code or notes), so a function can be placed without reading all of it.
"""
import argparse, csv, os, re

HOME = os.path.join(os.environ.get('LWE_IDA_DIR', os.path.expanduser('~/ida')), 'wallpaper64_2842')
decl = re.compile(r'^\s+[A-Za-z_][\w \*\[\]]*? \**[A-Za-z_]\w*(\[\d+\])?;\s*(//.*)?$')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('eas', nargs='+')
    ap.add_argument('-n', type=int, default=30)
    ap.add_argument('-d', default=HOME + '/dec_all')
    ap.add_argument('-t', default=HOME + '/classify/functions.tsv')
    a = ap.parse_args()
    rows = {r['ea']: r for r in csv.DictReader(open(a.t), delimiter='\t')}
    texts = {}
    for ea in a.eas:
        ea = ea.lower().replace('sub_', '')
        path = '%s/%s.c' % (a.d, ea)
        if not os.path.exists(path):
            print('=== %s: no decompile' % ea)
            continue
        text = open(path).read()
        body = [l for l in text.split('\n') if not decl.match(l)]
        r = rows.get(ea, {})
        print('=== %s size %s %s %s %s' % (ea, r.get('size'), r.get('class'), r.get('status'), r.get('our_code') or r.get('notes') or ''))
        calls = sorted(set(re.findall(r'sub_([0-9A-F]{9})', text)))
        known = []
        for c in calls:
            k = rows.get(c.lower())
            if k and k['status'] in ('cited', 'ported-partial', 'ported', 'read'):
                known.append('%s:%s' % (c.lower(), (k['our_code'] or k['notes'])[:28]))
        if known:
            print('callees known:', ' '.join(known[:8]))
        print('\n'.join(body[:a.n]))


main()

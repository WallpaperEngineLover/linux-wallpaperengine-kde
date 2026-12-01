#!/usr/bin/env python3
"""Print functions out of a monolithic dec_all.c (the files that have no per function folder).

    decfn.py <dec_all.c> [-n lines] [-c] <ea>...

-n limits the body lines, -c drops the local variable declarations. An ea is hex with or without 0x or sub_.
"""
import argparse
import re

DECL = re.compile(r'^\s+[A-Za-z_][\w \*\[\]]*? \**[A-Za-z_]\w*(\[\d+\])?;\s*(//.*)?$')


def load(path):
    funcs, name, buf = {}, None, []
    for line in open(path, errors='replace'):
        m = re.match(r'^//// 0x([0-9a-fA-F]+) ', line)
        if m:
            if name:
                funcs[name] = buf
            name, buf = m.group(1).lower().lstrip('0') or '0', []
        elif name:
            buf.append(line.rstrip('\n'))
    if name:
        funcs[name] = buf
    return funcs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dec')
    ap.add_argument('eas', nargs='+')
    ap.add_argument('-n', type=int, default=0)
    ap.add_argument('-c', action='store_true')
    a = ap.parse_args()
    funcs = load(a.dec)
    for ea in a.eas:
        key = ea.lower().replace('sub_', '').replace('0x', '').lstrip('0')
        body = funcs.get(key)
        if body is None:
            print('=== %s: not found' % ea)
            continue
        if a.c:
            body = [l for l in body if not DECL.match(l)]
        if a.n:
            body = body[:a.n]
        print('=== %s' % key)
        print('\n'.join(body))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Readable view of one decompiled function of a monolithic dec_all.c.

    readfn.py <dec_all.c> [-n lines] [-w width] <ea>...

Drops the local declarations and the std::string/vector free boilerplate (`if ( vN > 0xF )` blocks and the
std::string reset runs: two or more `vN = 0;` / `vN = 15;` lines with the first byte cleared among them; other
zero or 15 assignments are kept, they can be the body of an unbraced `if` or a real initial value), keeps strings,
constants and calls. The editor handlers are 20 to 100 KB of
decompile and mostly this boilerplate.
"""
import argparse
import re
import sys

DECL = re.compile(r'^\s+[A-Za-z_][\w \*\[\]]*? \**[A-Za-z_]\w*(\[\d+\])?;\s*(//.*)?$')
FREE_IF = re.compile(r'^(\s*)if \( (\w+) > 0xF(u|LL|ull)? \)\s*$')
RESET = re.compile(r'^\s*(?:v\d+ = (?:0|15);|LOBYTE\(v\d+\) = 0;|\*\(_BYTE \*\)v\d+ = 0;)\s*$')
BYTE_RESET = re.compile(r'^\s*(?:LOBYTE\(v\d+\) = 0;|\*\(_BYTE \*\)v\d+ = 0;)\s*$')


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


def clean(lines):
    out, i = [], 0
    while i < len(lines):
        l = lines[i]
        if DECL.match(l):
            i += 1
            continue
        m = FREE_IF.match(l)
        if m and i + 1 < len(lines) and lines[i + 1].strip() == '{':
            depth, j = 0, i + 1
            while j < len(lines):
                depth += lines[j].count('{') - lines[j].count('}')
                j += 1
                if depth == 0:
                    break
            i = j
            continue
        if RESET.match(l):
            run = i
            while run < len(lines) and RESET.match(lines[run]):
                run += 1
            if run - i >= 2 and any(BYTE_RESET.match(x) for x in lines[i:run]):
                i = run
                continue
        out.append(l)
        i += 1
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dec')
    ap.add_argument('eas', nargs='+')
    ap.add_argument('-n', type=int, default=0)
    ap.add_argument('-w', type=int, default=200)
    a = ap.parse_args()
    funcs = load(a.dec)
    for ea in a.eas:
        key = ea.lower().replace('sub_', '').replace('0x', '').lstrip('0')
        body = funcs.get(key)
        if body is None:
            print('=== %s: not found' % ea)
            continue
        body = clean(body)
        if a.n:
            body = body[:a.n]
        print('=== %s (%d lines)' % (ea, len(body)))
        for l in body:
            print(l[:a.w])


if __name__ == '__main__':
    sys.exit(main())

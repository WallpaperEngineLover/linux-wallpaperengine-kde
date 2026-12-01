#!/usr/bin/env python3
"""Compare a 32 bit Wallpaper Engine binary with its 64 bit twin by what they contain, not by function.

    twin_strings.py <wallpaper_engine dir> [name ...]

For each pair (wallpaper32.exe / wallpaper64.exe, bin/<name>32.<ext> / bin/<name>64.<ext>) prints the readable strings that
one side has and the other does not, after dropping what a different compiler target makes up on its own: C++ mangled
names, runs of x64 push/rex opcodes that look like text, and strings that appear in the other file under a one character
shift (short strings are built from immediates on x64, so their bytes sit in code instead of the string table). Also lists
the D:\\dev\\we source paths each side asserts from. Matching sets mean the twin is the same source.
"""
import os
import re
import sys

PAIRS = [('wallpaper32.exe', 'wallpaper64.exe')] + [
    ('bin/%s32.%s' % (n, e), 'bin/%s64.%s' % (n, e)) for n, e in [
        ('scenescript', 'dll'), ('mediaextensions', 'dll'), ('resourcecompiler', 'exe'), ('resourceutil', 'dll'),
        ('cloneextensions', 'dll'), ('diagnostics', 'exe'), ('steammdmp', 'dll'), ('steamredownloadfixer', 'exe'),
        ('shellhook', 'dll'), ('applicationwallpaperinject', 'exe'), ('winrtutil', 'exe')]]


def texts(data):
    found = set(m.group().decode('latin1') for m in re.finditer(rb'[\x20-\x7e]{8,}', data))
    found |= set(m.group().decode('utf-16le') for m in re.finditer(rb'(?:[\x20-\x7e]\x00){8,}', data))
    keep = set()
    for s in found:
        if s.startswith('.?A') or '@@' in s:
            continue
        if not re.fullmatch(r"[\w .,:;/\\%()\[\]{}<>=+\-*&|!?'\"#@$-]*", s) or not re.search(r'[A-Za-z]{5,}', s):
            continue
        if sum(c in 'aeiouAEIOU ' for c in s) / len(s) < 0.25:
            continue
        keep.add(s)
    return keep


def contains(s, data):
    for cand in (s, s[1:], s[:-1], s[1:-1]):
        if len(cand) >= 6 and (cand.encode('latin1', 'ignore') in data or cand.encode('utf-16le') in data):
            return True
    return False


def source_paths(data):
    found = set(m.group().decode('latin1').lower() for m in re.finditer(rb'[dD]:\\dev\\we\\[\x20-\x7e]{4,}', data))
    found |= set(m.group().decode('utf-16le').lower() for m in re.finditer(
        rb'(?:[dD]\x00:\x00\\\x00d\x00e\x00v\x00\\\x00w\x00e\x00\\\x00)(?:[\x20-\x7e]\x00){4,}', data))
    return {p.replace('/', '\\') for p in found}


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    root = sys.argv[1]
    only = sys.argv[2:]
    for a, b in PAIRS:
        if only and not any(o in a for o in only):
            continue
        pa, pb = os.path.join(root, a), os.path.join(root, b)
        if not (os.path.exists(pa) and os.path.exists(pb)):
            print('missing', a, b)
            continue
        da, db = open(pa, 'rb').read(), open(pb, 'rb').read()
        ta, tb = texts(da), texts(db)
        only32 = sorted(s for s in ta - tb if not contains(s, db))
        only64 = sorted(s for s in tb - ta if not contains(s, da))
        sa, sb = source_paths(da), source_paths(db)
        print('%s: text %d / %d, only in 32 bit %d, only in 64 bit %d; source paths only 32 %s, only 64 %s'
              % (a, len(ta), len(tb), len(only32), len(only64), sorted(sa - sb), sorted(sb - sa)))
        for s in only32[:6]:
            print('    32:', s[:90])
        for s in only64[:6]:
            print('    64:', s[:90])


if __name__ == '__main__':
    main()

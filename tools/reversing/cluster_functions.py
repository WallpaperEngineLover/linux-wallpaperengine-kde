#!/usr/bin/env python3
"""Groups the functions of one status by the shape of their decompile, so one reading covers a whole group.

    cluster_functions.py <ida db dir> <status regex>

Addresses, local names and numbers are normalised away, so the 14 enum to JSON writers or the property registry
lookups of the editor (one copy per class) fall into one group each. Prints the group sizes with their addresses
(groups of one are only counted).
"""
import collections
import csv
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decfn import load

DECL = re.compile(r'\n\s+[A-Za-z_][\w \*\[\]]*? \**[A-Za-z_]\w*(\[\d+\])?;\s*(//[^\n]*)?')


def norm(text):
    text = DECL.sub('', text)
    text = re.sub(r'sub_[0-9A-F]+', 'F', text)
    text = re.sub(r'(qword|dword|byte|off|unk|xmmword|word)_[0-9A-F]+', 'G', text)
    text = re.sub(r'\bv\d+\b', 'v', text)
    text = re.sub(r'\ba\d+\b', 'a', text)
    text = re.sub(r'0x[0-9A-Fa-f]+|\b\d+\b', 'N', text)
    return re.sub(r'\s+', ' ', text)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    base, status = sys.argv[1:3]
    with open(os.path.join(base, 'classify', 'functions.tsv')) as f:
        rows = [r for r in csv.reader(f, delimiter='\t') if r[0] != 'ea' and re.fullmatch(status, r[3])]
    dec = os.path.join(base, 'dec_all.c')
    if not os.path.exists(dec):
        dec = os.path.join(base, 'dec_app.c')
    funcs = load(dec)
    groups = collections.defaultdict(list)
    for r in rows:
        body = '\n'.join(funcs.get(r[0].lower().lstrip('0'), ['<none>']))
        groups[norm(body)].append((r[0], int(r[1])))
    ordered = sorted(groups.values(), key=lambda g: -len(g))
    for g in ordered:
        if len(g) > 1:
            print(len(g), g[0][1], ' '.join(ea for ea, _ in g))
    print('groups', len(ordered), 'singletons', sum(1 for g in ordered if len(g) == 1))


if __name__ == '__main__':
    main()

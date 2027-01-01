#!/usr/bin/env python3
"""Functions whose calls and strings come in another order than in their closest function of the old build.

    call_order.py <functions.tsv> <status> <old dec_all.c or folder> <new dec_all.c> <nearest_diff index> [least similarity]

condense.py and nearest_diff.py compare lines as sets. Here the calls, strings and float constants that occur exactly once on both
sides are put in the order of the text and the ones that moved are printed: ea, old ea, similarity, moved / shared, the moved ones.
The decompiler may lay out blocks differently, so a hit has to be read.
"""
import bisect
import csv
import re
import sys
from collections import Counter

from carry_notes import bodies

TOKEN = re.compile(r'"(?:[^"\\\n]|\\.){3,}"|\b[A-Za-z_]\w*(?= ?\()|\b\d+\.\d+(?:e[-+]?\d+)?')
SKIP = re.compile(r'^(if|while|for|switch|return|sizeof|__fastfail|LODWORD|HIDWORD|LOBYTE|LOWORD|HIWORD|BYTE\d|WORD\d|_mm_\w+|_Interlocked\w+|'
                  r'memset|memcpy|memmove|j_\w+|_?free|__\w+|0\.0|1\.0)$')


def tokens(text, names):
    found = []
    for token in TOKEN.findall(text[text.find('{'):]):
        if token.startswith('sub_'):
            token = names.get(token[4:].lower())
        if token and not SKIP.match(token):
            found.append(token)
    return found


def moved(order):
    """what is left of `order` without its longest rising run"""
    tails, at, back = [], [], []
    for i, value in enumerate(order):
        k = bisect.bisect_left(tails, value)
        tails[k:k + 1] = [value]
        at[k:k + 1] = [i]
        back.append(at[k - 1] if k else -1)
    keep, i = set(), at[-1] if at else -1
    while i >= 0:
        keep.add(i)
        i = back[i]
    return [i for i in range(len(order)) if i not in keep]


def main():
    if len(sys.argv) < 6:
        sys.exit(__doc__)
    rows = list(csv.DictReader(open(sys.argv[1]), delimiter='\t', quoting=csv.QUOTE_NONE))
    old, new = bodies(sys.argv[3]), bodies(sys.argv[4])
    names_new = {r['ea'].lower(): 'sub_' + r['old_ea'].lower() for r in rows if r['old_ea']}
    names_old = {ea: 'sub_' + ea for ea in old}
    least = float(sys.argv[6]) if len(sys.argv) > 6 else 0.35
    near = {}
    for line in open(sys.argv[5]):
        part = line.split()
        if len(part) > 2 and part[2] != '-':
            near[part[1].lower()] = (part[2].lower(), float(part[0]))
    count = Counter()
    for row in rows:
        ea = row['ea'].lower()
        if row['status'] != sys.argv[2]:
            continue
        twin, share = near.get(ea, (None, 0))
        if twin not in old or ea not in new or share < least:
            count['no counterpart'] += 1
            continue
        a, b = tokens(old[twin], names_old), tokens(new[ea], names_new)
        once = {t for t, n in Counter(a).items() if n == 1} & {t for t, n in Counter(b).items() if n == 1}
        if len(once) < 2:
            count['too little shared'] += 1
            continue
        place = {t: i for i, t in enumerate(a)}
        both = [t for t in b if t in once]
        gone = moved([place[t] for t in both])
        count['moved' if gone else 'same order'] += 1
        if gone:
            print('%s\t%s\t%.2f\t%d/%d\t%s' % (ea, twin, share, len(gone), len(both), ' '.join(both[i][:50] for i in gone[:6])))
    print(dict(count), file=sys.stderr)


if __name__ == '__main__':
    main()

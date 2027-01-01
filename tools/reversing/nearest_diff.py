#!/usr/bin/env python3
"""Diff the functions carry_notes.py could not match against the old build's most similar function.

    nearest_diff.py <functions.tsv> <old dec_all.c or folder> <new dec_all.c> <outdir> [status,status...]

logic_diff.py --new only shows lines that occur nowhere in the old build, so a changed comparison that some other function has as
well stays hidden. Here every function gets the old function with the most lines in common, rare lines counting more, and the two
are compared as multisets of reduced lines. Library shaped lines and container plumbing are left out. One file per function with differences and
<outdir>/index: similarity, function, old function, lines gone, lines added, first string of the function; sorted by similarity,
highest first. "-" in place of the old function means nothing comes close, that function has to be read. Default status: checked29.
"""
import collections
import csv
import math
import os
import re
import sys

from carry_notes import TEXT, bodies
from logic_diff import lines, logical, reduced

FAR = 0.35
# hash table load factors, container size limits, small string and allocation checks, plain calls and assignments
NOISE = re.compile(r'& 1[u)]* ?\||\) ?& 1 \||>> 1\)\)|== 0x[0-9A-F]{12,}|[<>]=? ?(7|8|0xF|0x1F)u?\b|\+ 39|= &(off|unk)_|&= 1u|'
                   r'^for \( ?\w+ = [^;]*; ?\w+ != |^while \( ?\w+ != |0x[0-9A-F]{14,}|cstr_|^&?[\w:]+[,)]|^return \w+\(')
MEANT = re.compile(r'\d\.\d|[<>]=?(?!>)|==|!=|(?<!&)&(?!&) ?(0x|\d)|(?<!\|)\|(?!\|)|fmod|sqrt|_mm_(add|sub|mul|div|max|min|cmp)|"')
COMMON = 400


def features(text):
    return [(number, line, reduced(line)) for number, line in lines(text)]


def main():
    if len(sys.argv) < 5:
        sys.exit(__doc__)
    statuses = set((sys.argv[5] if len(sys.argv) > 5 else 'checked29').split(','))
    rows = [row for row in csv.DictReader(open(sys.argv[1]), delimiter='\t', quoting=csv.QUOTE_NONE) if row['status'] in statuses]
    old = {ea: features(text) for ea, text in bodies(sys.argv[2]).items()}
    new = bodies(sys.argv[3])
    out = sys.argv[4]
    os.makedirs(out, exist_ok=True)

    counts = {ea: collections.Counter(key for _, _, key in side) for ea, side in old.items()}
    holders = collections.defaultdict(list)
    for ea, count in counts.items():
        for key in count:
            holders[key].append(ea)
    weight = {key: math.log(1 + len(old) / len(eas)) for key, eas in holders.items()}
    unseen = math.log(1 + len(old))
    total = {ea: sum(weight[key] * n for key, n in count.items()) for ea, count in counts.items()}

    index = []
    for row in rows:
        side = features(new[row['ea']])
        count = collections.Counter(key for _, _, key in side)
        size = sum(weight.get(key, unseen) * n for key, n in count.items())
        shared = collections.Counter()
        for key, n in count.items():
            if len(holders.get(key, ())) <= COMMON:
                for ea in holders.get(key, ()):
                    shared[ea] += weight[key] * min(n, counts[ea][key])
        best, score = None, 0.0
        for ea, _ in shared.most_common(12):
            common = sum(weight[key] * min(n, counts[ea][key]) for key, n in count.items() if key in counts[ea])
            likeness = 2 * common / max(size + total[ea], 1e-9)
            if likeness > score:
                best, score = ea, likeness
        text = TEXT.search(new[row['ea']])
        text = text.group(1)[:60] if text else ''
        if best is None or score < FAR:
            index.append((score, row['ea'], '-', 0, len(side), text))
            continue
        gone, added = counts[best] - count, count - counts[best]
        changes = []
        for sign, lot, left in (('-', old[best], gone), ('+', side, added)):
            for number, line, key in lot:
                if left[key] > 0 and logical(line) and MEANT.search(line.replace('->', '')) and not NOISE.search(line):
                    left[key] -= 1
                    changes.append((sign, number, line))
        index.append((score, row['ea'], best, sum(c[0] == '-' for c in changes), sum(c[0] == '+' for c in changes), text))
        if changes:
            with open(os.path.join(out, row['ea']), 'w') as target:
                target.writelines('%s %d: %s\n' % (sign, number, line[:200]) for sign, number, line in changes)
    with open(os.path.join(out, 'index'), 'w') as target:
        for score, ea, best, minus, plus, text in sorted(index, reverse=True):
            target.write('%.3f %s %s -%d +%d %s\n' % (score, ea, best, minus, plus, text))
    clean = sum(1 for entry in index if entry[2] != '-' and entry[3] + entry[4] == 0)
    far = sum(1 for entry in index if entry[2] == '-')
    print('%d functions: %d without a change in logic, %d with one, %d unlike anything old' % (
        len(index), clean, len(index) - clean - far, far))


if __name__ == '__main__':
    main()

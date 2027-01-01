#!/usr/bin/env python3
"""Carry the status notes of one build's functions over to another build's.

    carry_notes.py <functions.tsv> <old dec_all.c or folder of one file per function> <new dec_all.c> <out.tsv>

A function is the same when its pseudocode is equal once addresses, variable numbers and labels are gone ("same"); of the rest a
pair that only one function on each side shares its rare strings, its place between two matched neighbours or its called matched
functions with is a "twin" to read again; everything else is "new". Prints the totals and the largest new functions.
"""
import collections
import csv
import os
import re
import sys

NAMES = re.compile(r'\b(sub|dword|qword|xmmword|ymmword|unk|off|byte|word|loc|flt|dbl|stru|nullsub|def|jpt|asc|a[A-Z]\w*)_?[0-9A-Za-z_]*')
CALL = re.compile(r'\bsub_([0-9A-Fa-f]+)')
TEXT = re.compile(r'"((?:[^"\\\n]|\\.){4,})"')


def bodies(path):
    found = collections.OrderedDict()
    if os.path.isdir(path):
        for name in sorted(os.listdir(path)):
            ea = re.search(r'([0-9a-fA-F]{7,})', name)
            if ea:
                found[ea.group(1).lower()] = open(os.path.join(path, name), errors='replace').read()
        return found
    name, lines = None, []
    for line in open(path, errors='replace'):
        head = re.match(r'^//// 0x([0-9a-f]+) ', line)
        if head:
            if name:
                found[name] = ''.join(lines)
            name, lines = head.group(1), []
        elif name:
            lines.append(line)
    found[name] = ''.join(lines)
    return found


def shape(text):
    text = re.sub(r'//.*', '', text)
    text = NAMES.sub('N', text)
    text = re.sub(r'\b[va]\d+\b', 'V', text)
    text = re.sub(r'LABEL_\d+', 'L', text)
    return re.sub(r'\s+', '', text)


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    notes = {row['ea'].lower().lstrip('0'): row for row in csv.DictReader(open(sys.argv[1]), delimiter='\t', quoting=csv.QUOTE_NONE)}
    old, new = bodies(sys.argv[2]), bodies(sys.argv[3])
    sides = [{ea: shape(text) for ea, text in side.items()} for side in (old, new)]
    groups = [collections.defaultdict(list) for _ in sides]
    for side, group in zip(sides, groups):
        for ea, key in side.items():
            group[key].append(ea)
    pairs, kind = {}, {}

    def pair(a, b, how):
        if a not in taken and b not in pairs:
            pairs[b], kind[b] = a, how
            taken.add(a)

    taken = set()
    for key, there in groups[1].items():
        here = groups[0].get(key, [])
        if len(here) == len(there):
            for a, b in zip(here, there):
                pair(a, b, 'same')
    uses = [collections.defaultdict(set) for _ in sides]
    for side, use in zip((old, new), uses):
        for ea, text in side.items():
            for word in set(TEXT.findall(text)):
                use[word].add(ea)
    votes = collections.defaultdict(collections.Counter)
    for word, there in uses[1].items():
        here = uses[0].get(word, ())
        if 0 < len(here) <= 3 and len(there) <= 3:
            for b in there:
                for a in here:
                    votes[b][a] += 1
    for b, counter in sorted(votes.items(), key=lambda item: -item[1].most_common(1)[0][1]):
        best = [a for a, _ in counter.most_common() if a not in taken][:1]
        if b not in pairs and best:
            pair(best[0], b, 'twin')
    order = [list(old), list(new)]
    at = {ea: index for index, ea in enumerate(order[0])}
    for _ in range(6):
        for index, b in enumerate(order[1]):
            if b in pairs or index == 0 or index + 1 >= len(order[1]):
                continue
            before, after = pairs.get(order[1][index - 1]), pairs.get(order[1][index + 1])
            for step, anchor in ((1, before), (-1, after)):
                if anchor and 0 <= at[anchor] + step < len(order[0]):
                    a = order[0][at[anchor] + step]
                    size = (len(sides[0][a]) + 1) / (len(sides[1][b]) + 1)
                    if a not in taken and 0.6 < size < 1.7:
                        pair(a, b, 'twin')
                        break
    with open(sys.argv[4], 'w') as out:
        out.write('ea\tsize\tmatch\told_ea\tstatus\tour_code\tnotes\n')
        for b in order[1]:
            note = notes.get(pairs.get(b, '').lstrip('0'), {})
            out.write('\t'.join((b, str(len(new[b])), kind.get(b, 'new'), pairs.get(b, ''), note.get('status') or '', note.get('our_code') or '',
                                 note.get('notes') or '')) + '\n')
    print(collections.Counter(kind.get(b, 'new') for b in order[1]))
    relevant = lambda b: not (notes.get(pairs.get(b, '').lstrip('0'), {}).get('status') or '').startswith(('irrelevant', 'trivial'))
    print('twins of functions that matter:', sum(1 for b in order[1] if kind.get(b) == 'twin' and relevant(b)))
    for b in sorted((b for b in order[1] if b not in pairs), key=lambda b: -len(new[b]))[:40]:
        print(b, len(new[b]), ', '.join(sorted(set(TEXT.findall(new[b])))[:6])[:110])


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""What really changed between two builds' versions of a function, for the twins carry_notes.py found.

    logic_diff.py <functions.tsv> <old dec_all.c or folder> <new dec_all.c> <outdir> [status,status...]
    logic_diff.py <functions.tsv> <old dec_all.c or folder> <new dec_all.c> <outdir> --new

Both decompiles are reduced line by line (casts, addresses, variable names, struct offsets and labels dropped) and compared as
sets, so moved blocks, other register choices and a shifted struct layout do not show. Of the lines only one side has, those with a
comparison, a float constant, a bit test, a float operation or a string are kept. One file per function ("-" old, "+" new, with the
line's number) and <outdir>/index, fewest changes first. Default statuses: cited, ported, ported-partial, read-app.

A whole-function constant or string sweep misses what this shows: the settings conversion of models older than MDLV0026 was three
multiplications at the end of a 157 KB loader.

--new is for the functions without a match: of each only the lines that occur nowhere in the old build, whatever they do.
"""
import collections
import csv
import os
import re
import sys

from carry_notes import NAMES, bodies

DECLARATION = re.compile(r'^(const |unsigned |struct |volatile )*[\w:]+[\w:<> ,]*[ *]+(v\d+|[A-Z]\w*)(\[\d+\])*( *\[\d+\])*;$')
CAST = re.compile(r'\((?:(?:const |unsigned |struct |volatile |signed )*(?:_?[A-Z][A-Z_0-9]*\d*|__int\d+|int|char|float|void|double|bool|'
                  r'unsigned|signed|__m128i?|__m128d|__fastcall|LPVOID)[ *]*)\)')
RULES = [(CAST, ''), (NAMES, 'N'), (re.compile(r'\.m128(i?)_(f|i|u)\d+\[\d\]'), ''),
         (re.compile(r'[+-] ?(0x)?[0-9A-Fa-f]+(uLL|LL|i64|u)?(?=[\),\]])'), ''), (re.compile(r'\[(\d+|[va]\d+)\]'), ''),
         (re.compile(r'\b(S?LODWORD|HIDWORD|LOBYTE|BYTE\d|DWORD\d|WORD\d|LOWORD|HIBYTE)\b'), ''),
         (re.compile(r'\b[va]\d+\b|\blpMem\b|\bresult\b'), 'V'), (re.compile(r'\b(\d+|0x[0-9A-Fa-f]+)(uLL|LL|u|i64)\b'), r'\1'),
         (re.compile(r'LABEL_\d+'), 'L'), (re.compile(r'[\s&*()]+'), '')]
LOGIC = re.compile(r'\d\.\d|[<>]=?|==|!=|&|\||fmod|sqrt|_mm_(add|sub|mul|div|max|min|cmp|and|or)|"')
LIBRARY = re.compile(r'json_value|Alloc|0x1F\b|- 8LL|0x1FFFFFFF|0x7FFFFFFF|0x1000\b|CBF29CE484222325|100000001B3|goto')


def lines(text):
    for number, line in enumerate(text.splitlines()):
        line = re.sub(r'//.*', '', line).strip()
        if line and not DECLARATION.match(line):
            yield number, line


def reduced(line):
    for pattern, replacement in RULES:
        line = pattern.sub(replacement, line)
    return line


def logical(line):
    return not LIBRARY.search(line) and bool(LOGIC.search(re.sub(r'\(\w+[ *]*\)|->', '', line)))


def unmatched(rows, old, new, out):
    known = {reduced(line) for text in old.values() for _, line in lines(text)}
    count = 0
    for row in rows:
        fresh = [(n, line) for n, line in lines(new[row['ea']]) if reduced(line) not in known and not LIBRARY.search(line)]
        if row['match'] == 'new' and fresh:
            count += 1
            with open(os.path.join(out, row['ea']), 'w') as target:
                target.writelines('+ %d: %s\n' % (n, line[:170]) for n, line in fresh)
    print(count, 'unmatched functions with lines the old build does not have')


def main():
    if len(sys.argv) < 5:
        sys.exit(__doc__)
    if sys.argv[5:] == ['--new']:
        os.makedirs(sys.argv[4], exist_ok=True)
        rows = csv.DictReader(open(sys.argv[1]), delimiter='\t', quoting=csv.QUOTE_NONE)
        return unmatched(rows, bodies(sys.argv[2]), bodies(sys.argv[3]), sys.argv[4])
    statuses = set((sys.argv[5] if len(sys.argv) > 5 else 'cited,ported,ported-partial,read-app').split(','))
    old, new, out = bodies(sys.argv[2]), bodies(sys.argv[3]), sys.argv[4]
    os.makedirs(out, exist_ok=True)
    index = []
    for row in csv.DictReader(open(sys.argv[1]), delimiter='\t', quoting=csv.QUOTE_NONE):
        if row['match'] != 'twin' or row['status'] not in statuses:
            continue
        sides = [list(lines(old[row['old_ea']])), list(lines(new[row['ea']]))]
        known = [collections.Counter(reduced(line) for _, line in side) for side in sides]
        only = [[(n, line) for n, line in side if reduced(line) not in other and logical(line)] for side, other in zip(sides, known[::-1])]
        index.append((len(only[0]) + len(only[1]), row['ea'], row['old_ea'], len(only[0]), len(only[1]), row['our_code'][:60], row['notes'][:90]))
        with open(os.path.join(out, row['ea']), 'w') as target:
            for sign, side in zip('-+', only):
                target.writelines('%s %d: %s\n' % (sign, n, line[:170]) for n, line in side)
    with open(os.path.join(out, 'index'), 'w') as target:
        for total, ea, old_ea, gone, added, code, notes in sorted(index):
            target.write('%s %s -%d +%d %s %s\n' % (ea, old_ea, gone, added, code, notes))
    print(len(index), 'twins,', sum(1 for entry in index if entry[0] == 0), 'without a change in logic')


if __name__ == '__main__':
    main()

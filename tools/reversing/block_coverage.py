#!/usr/bin/env python3
"""What the compile probes never reach in the real resourcecompiler64.exe. The probes compare its output byte for byte with
ours, so code they run is checked; what is left has to be read or needs a new case.

    block_coverage.py blocks <copy of the .i64> <blocks.txt> [<first ea> <last ea>]      lists the basic blocks (idalib)
    WE_COMPILE_TRACE=<blocks.txt> <any probe that uses we_compile.sh>                    records runs in <blocks.txt>.hits/
    block_coverage.py report <blocks.txt> <functions.tsv> [status regex]                 per function: size, blocks missed
    block_coverage.py missed <blocks.txt> <ea> [...]                                     the missed blocks of a function
"""
import collections
import csv
import glob
import re
import sys


def list_blocks(database, out, first, last):
    import idapro
    idapro.open_database(database, False)
    import ida_funcs
    import ida_gdl
    import idautils
    with open(out, 'w') as listing:
        for ea in idautils.Functions(first, last):
            for block in ida_gdl.FlowChart(ida_funcs.get_func(ea), flags=ida_gdl.FC_NOEXT | ida_gdl.FC_PREDS):
                if block.end_ea > block.start_ea:
                    listing.write('%x %x %x\n' % (ea, block.start_ea, block.end_ea))
    idapro.close_database(False)


def load(path):
    functions = collections.OrderedDict()
    for line in open(path):
        ea, start, end = (int(v, 16) for v in line.split())
        functions.setdefault(ea, []).append((start, end))
    hits = set()
    for run in glob.glob(path + '.hits/*.txt'):
        hits.update(int(line, 16) for line in open(run) if line.strip())
    return functions, hits


def report(path, table, status):
    functions, hits = load(path)
    states = {int(row[0], 16): row[4] for row in csv.reader(open(table), delimiter='\t') if len(row) > 4 and row[0] != 'ea'}
    rows, total, seen = [], 0, 0
    for ea, blocks in functions.items():
        if not re.search(status, states.get(ea, '')):
            continue
        size = sum(end - start for start, end in blocks)
        missed = [(start, end) for start, end in blocks if start not in hits]
        gone = sum(end - start for start, end in missed)
        total, seen = total + size, seen + size - gone
        rows.append((gone, size, len(missed), len(blocks), ea))
    for gone, size, missed, blocks, ea in sorted(rows, reverse=True):
        print('%x %-10s %6d of %6d bytes missed, %4d of %4d blocks%s' % (ea, states.get(ea, '?')[:10], gone, size, missed, blocks, '  never called' if gone == size else ''))
    print('%d functions, %d of %d bytes run (%.1f %%)' % (len(rows), seen, total, 100 * seen / max(total, 1)))


if __name__ == '__main__':
    a = sys.argv[1:]
    if a[:1] == ['blocks'] and len(a) >= 3:
        list_blocks(a[1], a[2], *(int(v, 16) for v in a[3:5] or ('140001000', '140126000')))
    elif a[:1] == ['report'] and len(a) >= 3:
        report(a[1], a[2], a[3] if len(a) > 3 else '')
    elif a[:1] == ['missed'] and len(a) >= 3:
        functions, hits = load(a[1])
        for ea in (int(v, 16) for v in a[2:]):
            print('%x' % ea, ' '.join('%x-%x' % block for block in functions[ea] if block[0] not in hits))
    else:
        sys.exit(__doc__)

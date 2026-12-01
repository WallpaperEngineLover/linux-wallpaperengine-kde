#!/usr/bin/env python3
"""Lists what the editor's panel descriptor builders of wallpaperui.exe put into each row: for every function of
the given status whose strings include `ui_*` labels it prints the property key, label id, extra arguments
and the condition expressions, one line per call, taken straight from the decompile.

    panel_catalogue.py <ida db dir> <status regex>
"""
import csv
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decfn import load

STR = re.compile(r'\(__int64\)"([^"]*)"|"((?:[^"\\]|\\.)*)"')
CALL = re.compile(r'(sub_[0-9A-F]+)\(')


def main():
    base, status = sys.argv[1:3]
    rows = {int(r[0], 16): r for r in csv.reader(open(os.path.join(base, 'classify', 'functions.tsv')), delimiter='\t') if r[0] != 'ea'}
    want = []
    for line in open(os.path.join(base, 'classify', 'features.jsonl')):
        d = json.loads(line)
        r = rows.get(d['ea'])
        if r and re.fullmatch(status, r[3]) and any(s.startswith('ui_') for s in d['strings']):
            want.append((d['ea'], d['size'], r[3]))
    funcs = load(os.path.join(base, 'dec_all.c'))
    for ea, size, st in sorted(want):
        print('## %x (%d bytes, %s)' % (ea, size, st))
        for line in funcs.get('%x' % ea, []):
            if '"' not in line or 'json_value.cpp' in line or 'Failed to allocate' in line:
                continue
            strs = [a or b for a, b in STR.findall(line)]
            if not strs:
                continue
            call = CALL.search(line)
            nums = re.findall(r'(?<![\w.])(-?\d+\.\d+|-?\d+)(?![\w.])', re.sub(r'"[^"]*"', '', line.split('(', 1)[-1]))
            print('  %s %s %s' % (call.group(1) if call else '-', strs, nums[-4:]))
        print()


main()

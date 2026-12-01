#!/usr/bin/env python3
"""Short outline of decompiled functions for a reading pass over big handlers (wallpaperui.exe tables).

    skeleton.py <ida db dir> <ea> [ea ...] [-w width]

Per function: the editorObject method it is registered as (from <db>/editor/editor_api.md when that file exists) or\nthe genericSceneAction sub action it implements (editor/generic_scene_actions_native.md),
then the body cut down to the lines that carry meaning: string literals, calls of functions whose table note is not
plain runtime (callee note abbreviated behind the call), control flow (if / while / for / switch / case / return /
goto targets) and stores of constants into fields or globals (not into locals). Boilerplate the readfn cleanup knows (declarations, std::string
frees) is dropped first, JsonCpp value teardown switches are folded to `<jfree>`. A reading aid only: whatever a note
claims has to be checked in the full decompile (decfn.py / readfn.py).
"""
import csv
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decfn import load
from readfn import clean

CALL = re.compile(r'\bsub_([0-9A-F]{9})\b')
KEEP = re.compile(r'"|\bif \(|\bwhile \(|\bfor \(|\bswitch \(|\bcase \w+:|\breturn\b|^\s*LABEL_\d+:'
                  r'|^(\*\(|\w*(qword|dword|byte|word|xmmword|flt|dbl)_)[^;]*= -?(\d+(\.\d+)?|0x[0-9A-F]+)(u|LL|uLL|f)?;')
JFREE = re.compile(r'switch \( \(char\)v\d+ \) \{ case 0: case 1: case 2: case 3: case 5: break; .*?json_value\.cpp", 1076\); break; \}')
QUIET = ('irrelevant:stl', 'irrelevant:crt', 'trivial')
PLUMBING = QUIET + ('irrelevant:library', 'irrelevant:windows')


def api_methods(base):
    path = os.path.join(base, 'editor', 'editor_api.md')
    found = {}
    if not os.path.exists(path):
        return found
    for line in open(path, encoding='utf-8'):
        cells = [c.strip() for c in line.split('|')]
        if len(cells) > 3 and re.fullmatch(r'[0-9A-F]{9}', cells[2]):
            found.setdefault(cells[2].lower(), []).append(cells[1])
    actions = os.path.join(base, 'editor', 'generic_scene_actions_native.md')
    if os.path.exists(actions):
        for line in open(actions, encoding='utf-8'):
            cells = [c.strip() for c in line.split('|')]
            if len(cells) > 3:
                for ea in re.findall(r'sub_([0-9A-F]{9})', cells[2]):
                    found.setdefault(ea.lower(), []).append('genericSceneAction_' + cells[1])
    return found


def main():
    args = sys.argv[1:]
    width = 1600
    if '-w' in args:
        i = args.index('-w')
        width = int(args[i + 1])
        args = args[:i] + args[i + 2:]
    if len(args) < 2:
        sys.exit(__doc__)
    base = args[0]
    with open(os.path.join(base, 'classify', 'functions.tsv')) as f:
        table = {r['ea'].lower(): r for r in csv.DictReader(f, delimiter='\t')}
    methods = api_methods(base)
    funcs = load(os.path.join(base, 'dec_all.c'))
    for ea in (e.lower().replace('sub_', '') for e in args[1:]):
        body = clean(funcs.get(ea.lstrip('0'), []))
        row = table.get(ea, {})
        head = '### %s %s %s' % (ea, row.get('size', '?'), row.get('status', '?'))
        if ea in methods:
            head += ' ' + '/'.join(m if m.startswith('genericSceneAction_') else 'editorObject.' + m for m in methods[ea])
        print(head)
        text = ' '.join(l.strip() for l in body)
        text = JFREE.sub('<jfree>', text)
        parts = re.split(r'(?<=[;{}])\s+', text)
        kept = []
        for part in parts:
            calls = [c.lower() for c in CALL.findall(part) if c.lower() != ea]
            if KEEP.search(part) or any(not table.get(c, {}).get('status', '').startswith(PLUMBING) for c in calls):
                kept.append(part)
        out = ' '.join(kept)
        out = re.sub(r'__fastcall |__int64|unsigned ', lambda m: {'__fastcall ': '', '__int64': 'i64', 'unsigned ': 'u'}[m.group(0)], out)
        print(out[:width])
        seen = []
        for c in CALL.findall(out[:width]):
            c = c.lower()
            if c in seen or c == ea:
                continue
            seen.append(c)
            info = table.get(c)
            if info and info['notes'] and not info['status'].startswith(PLUMBING):
                print('   %s [%s] %s' % (c, info['status'], info['notes'][:100]))


if __name__ == '__main__':
    main()

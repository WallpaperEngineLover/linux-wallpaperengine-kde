#!/usr/bin/env python3
"""Member writes of a JsonCpp object builder in order, one line per function (wallpaperui.exe decompile).

    json_rows.py <ida db dir> <ea> [ea ...]

For every `sub_140236D90(<obj>, "<key>", "")` (Json::Value::operator[]) prints `key=<value>`, where the value is the
string literal copied into a JsonCpp string buffer just before (`strcpy`, bytes packed into DWORD / WORD / BYTE stores,
or `sub_140234C20("text", n)`), `bool:<x>` / `int:<x>` / `real` after a type byte 5 / 1 / 3, or `arg` when it came from
somewhere else (an argument, a computed value). Other calls of the body are listed by name after `|`. A reading aid, the
decompile stays the reference.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decfn import load

SET = re.compile(r'sub_140236D90\((\w+), "([^"]*)", ""\)')
STRCPY = re.compile(r'strcpy\(\(char \*\)\(v\d+ \+ 4\), "([^"]*)"\)')
LIT = re.compile(r'sub_140234C20\("([^"]*)", \d+\)')
PACKED = re.compile(r'\*\(_(DWORD|WORD|BYTE) \*\)\(v\d+ \+ (\d+)\) = (\d+);')
TYPE = re.compile(r'LOBYTE\(v\d+\) = (\d);')
BOOLV = re.compile(r'LOBYTE\(v\d+\) = (\w+);')
CALL = re.compile(r'\b(sub_[0-9A-F]{9})\(')
SKIP = {'sub_140236D90', 'sub_140234C20', 'sub_14096EC60', 'sub_140071970', 'sub_140234DA0', 'sub_140236CC0',
        'sub_140072260', 'sub_14052E6F0', 'sub_14096EC70', 'sub_140238A90', 'sub_14096F404', 'sub_1409D20D0',
        'sub_140235460'}


def packed(seg):
    data = {}
    for size, off, value in PACKED.findall(seg):
        off, value = int(off), int(value)
        if off < 4:
            continue
        width = {'BYTE': 1, 'WORD': 2, 'DWORD': 4}[size]
        for i, b in enumerate(value.to_bytes(width, 'little')):
            data[off - 4 + i] = b
    if not data:
        return None
    text = bytes(data[i] for i in range(max(data) + 1) if i in data)
    return text.split(b'\0')[0].decode('latin-1')


def rows(body):
    text = ' '.join(l.strip() for l in body)
    out, last = [], 0
    for m in SET.finditer(text):
        seg = text[last:m.start()]
        last = m.end()
        value = None
        for pattern in (STRCPY, LIT):
            found = pattern.findall(seg)
            if found:
                value = repr(found[-1])
        if value is None:
            p = packed(seg)
            if p:
                value = repr(p)
        if value is None:
            types = TYPE.findall(seg)
            kind = types[-1] if types else ''
            if kind == '5':
                b = [v for v in BOOLV.findall(seg) if v not in ('5',)]
                value = 'bool:' + (b[-1] if b else '?')
            elif kind == '1':
                value = 'int'
            elif kind == '3':
                value = 'real'
            else:
                value = 'arg'
        out.append('%s=%s' % (m.group(2), value))
    calls = []
    for c in CALL.findall(text):
        if c not in SKIP and c not in calls:
            calls.append(c)
    return out, calls


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    funcs = load(os.path.join(sys.argv[1], 'dec_all.c'))
    for ea in sys.argv[2:]:
        ea = ea.lower().replace('sub_', '')
        body = funcs.get(ea.lstrip('0'), [])
        out, calls = rows(body)
        print(ea, (body[0].strip()[:70] if body else '<none>'))
        print('   ', ', '.join(out), '|', ' '.join(calls))


if __name__ == '__main__':
    main()

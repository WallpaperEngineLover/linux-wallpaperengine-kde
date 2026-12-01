#!/usr/bin/env python3
"""Key / default value lists of the editor's "fill in what is missing" functions (wallpaperui.exe).

    json_defaults.py <ida db dir> [ea ...]

Such a function tests each key with `if ( !sub_1402370D0(a1, "<key>", "") )` (Json::Value::find) and, when it is absent,
creates the member with a default: a double from a 64 bit pattern (`= 0x4024000000000000LL` = 10.0), a small integer
(`= 4`), a string copied into a JsonCpp string buffer (`strcpy((char *)(v + 4), "...")`, or packed into DWORDs and bytes),
or a bool through `sub_1401F2C70(a1, "<key>", value)`. Without addresses every function of the table that tests at least
two keys this way is listed. Prints `ea key type value` lines; values the pattern does not cover are printed as `?`.
"""
import csv
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decfn import load

KEY = re.compile(r'if \( !sub_1402370D0\(a1, "([^"]+)", ""\) \)')
BOOL = re.compile(r'sub_1401F2C70\(\s*a1,\s*"([^"]+)",\s*(\w+)\)')
DOUBLE = re.compile(r'= 0x([0-9A-F]{16})LL;')
TYPE = re.compile(r'LOBYTE\(v\d+\) = (\d);')
INT = re.compile(r'\*\(_QWORD \*\)v\d+ = (-?(?:0x[0-9A-F]+|\d+));')
VARSET = re.compile(r'\b(v\d+) = (-?(?:0x[0-9A-F]+|\d+));')
ADDR = re.compile(r'sub_140234C20\(&?(?:dword|byte|qword|a\w*?)_?([0-9A-F]{9}), (\d+)\)')
STR = re.compile(r'strcpy\(\(char \*\)\(v\d+ \+ 4\), "([^"]*)"\);')
PACKED = re.compile(r'\*\(_(DWORD|BYTE|WORD|QWORD) \*\)\(v\d+ \+ (\d+)\) = (-?\d+)(?:LL)?;')
LEN = re.compile(r'\*\(_DWORD \*\)v\d+ = (\d+);')


EXE = None


def read_text(va, length):
    import pefile
    global PE
    if 'PE' not in globals():
        PE = pefile.PE(EXE, fast_load=True)
    rva = va - PE.OPTIONAL_HEADER.ImageBase
    return PE.get_data(rva, length).decode('latin-1')


def packed_string(segment):
    data = {}
    for size, off, value in PACKED.findall(segment):
        off, value = int(off), int(value)
        width = {'BYTE': 1, 'WORD': 2, 'DWORD': 4, 'QWORD': 8}[size]
        if off < 4:
            continue
        raw = (value & ((1 << (8 * width)) - 1)).to_bytes(width, 'little')
        for i, b in enumerate(raw):
            data[off - 4 + i] = b
    m = LEN.search(segment)
    if not data or not m:
        return None
    n = int(m.group(1))
    text = bytes(data.get(i, 0) for i in range(n))
    return text.decode('latin-1')


def parse(body):
    text = '\n'.join(body)
    out = []
    marks = [(m.start(), m.group(1)) for m in KEY.finditer(text)]
    for i, (pos, key) in enumerate(marks):
        end = marks[i + 1][0] if i + 1 < len(marks) else len(text)
        seg = text[pos:end]
        t = TYPE.search(seg)
        kind = {'1': 'int', '2': 'uint', '3': 'real', '4': 'string', '5': 'bool'}.get(t.group(1) if t else '', '?')
        value = '?'
        if kind == 'real':
            d = DOUBLE.search(seg)
            if d:
                value = repr(struct.unpack('<d', bytes.fromhex(d.group(1))[::-1])[0])
            elif re.search(r'\*\(_QWORD \*\)v\d+ = 0;', seg):
                value = '0.0'
        elif kind in ('int', 'uint'):
            n = INT.search(seg)
            if n:
                value = str(int(n.group(1), 0))
            else:
                used = re.search(r'sub_140235460\(&(v\d+)', seg)
                sets = dict(VARSET.findall(seg))
                if used and used.group(1) in sets:
                    value = str(int(sets[used.group(1)], 0))
        elif kind == 'string':
            s = STR.search(seg)
            value = repr(s.group(1)) if s else (repr(packed_string(seg)) if packed_string(seg) is not None else '?')
            a = ADDR.search(seg)
            if value == '?' and a and EXE:
                value = repr(read_text(int(a.group(1), 16), int(a.group(2))))
        elif kind == 'bool':
            b = re.search(r'LOBYTE\(v\d+\) = (\d);[^;]*\n?[^;]*;', seg)
            value = '?'
        out.append((key, kind, value))
    for key, value in BOOL.findall(text):
        out.append((key, 'bool', value))
    return out


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    global EXE
    base = sys.argv[1]
    exe = os.path.join(base, 'wallpaperui.exe')
    EXE = exe if os.path.exists(exe) else None
    funcs = load(os.path.join(base, 'dec_all.c'))
    eas = [e.lower().replace('sub_', '') for e in sys.argv[2:]]
    if not eas:
        with open(os.path.join(base, 'classify', 'functions.tsv')) as f:
            table = [r['ea'].lower() for r in csv.DictReader(f, delimiter='\t')]
        eas = [e for e in table if len(KEY.findall('\n'.join(funcs.get(e.lstrip('0'), [])))) >= 2]
    for ea in eas:
        for key, kind, value in parse(funcs.get(ea.lstrip('0'), [])):
            print(ea, key, kind, value)


if __name__ == '__main__':
    main()

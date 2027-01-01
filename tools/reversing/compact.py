#!/usr/bin/env python3
"""A function of wallpaperui 2.9.74 on one line without the JSON, string and container plumbing, the JSON helpers by name.

    compact.py <dec_all.c> <ea>[:<from>-<to>]...        characters <from> to <to>, else the first 7000

at / find = member of a node (made when missing / null), SET / COPY / append = written into a node. Braces are dropped, so which branch a line
belongs to has to be looked up in the decompile before anything is ported.
"""
import re
import sys

from carry_notes import bodies

NAME = {'180316FD0': 'at', '180317320': 'find', '180314C40': 'NULLJ', '180315C90': 'asInt', '180315BF0': 'asInt', '180315D30': 'asInt64', '180315870': 'asStr', '180315F80': 'asDouble', '180316360': 'size', '180316810': 'elem', '180315510': 'SET', '180315470': 'COPY', '180317660': 'append', '1803152C0': 'jstr', '180314CE0': 'jstrn', '180318480': 'isInt', '1803183E0': 'isUInt', '180318360': 'isInt32', '180318500': 'isNum', '1807D53E0': 'new', '18004EDB0': 'strset', '180DAB9C0': 'atof', '18032EEC0': 'LOG', '180316C60': 'jinit', '180315330': 'jcopy', '1803175D0': 'atK', '1803175A0': 'findK', '180075270': 'K'}
NOISE = re.compile(r'^\s*[{}]\s*$|sub_180079550|sub_1807D5430|sub_180316F00|sub_180315420|sub_180315180|lpMem|&= ~0x100|0x100000001B3|0xCBF29|^\s*(else|break;|continue;|do)\s*$|\+ 25\)|json_value\.cpp|"false"|__fastfail|_Xlen|\bLOBYTE\(v\d+\) = 0;|= 15;$|= nullptr;$|0x7FFFFFFFFFFFFFFF|\| 0xF\b|0x1000\b|> 0x1F|- 8LL\)|sub_180079A10|sub_180E21EA0|sub_180E22680|sub_180DA7CB0|sub_180318F20|sub_180DA8428|^\s*case \d:$|^\s*default:$|sub_18000FBA0|sub_180314D50|^\s*__int|^\s*v\d+ = 0;$|sub_180078C30|= 257;|\* = 32;|> 0xFu? \)$|memset\(|^\s*LABEL_\d+:$|^\s*goto|^\s*(int|char|float|double|unsigned|bool|_\w+|const|LPVOID|void|size_t|struct|std::)\b[^=(]*;')
CASTS = re.compile(r'\((?:unsigned |const |signed )*(?:__int64|__int128|__m128i?|int|char|float|double|__int8|__int16|_?[A-Z]*WORD|_BYTE|void|bool)[ *]*\)')


def compact(text):
    kept = []
    for line in text.split('\n'):
        if not NOISE.search(line):
            line = CASTS.sub('', line.strip())
            line = re.sub(r'sub_([0-9A-F]{9})', lambda m: NAME.get(m[1], 's_' + m[1][3:]), line)
            kept.append(re.sub(r', &?(unk_\w+|""|0)\)', ')', line))
    return re.sub(r'\s+', ' ', ' '.join(kept))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    functions = bodies(sys.argv[1])
    for wanted in sys.argv[2:]:
        ea, _, part = wanted.partition(':')
        first, last = map(int, part.split('-')) if part else (0, 7000)
        line = compact(functions[ea.lower()])
        print('##', ea, functions[ea.lower()].count('\n'), 'lines,', len(line), 'characters')
        print(line[first:last])


if __name__ == '__main__':
    main()

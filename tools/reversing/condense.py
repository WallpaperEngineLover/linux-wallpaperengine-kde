#!/usr/bin/env python3
"""Condensed reading of the functions of one status: twins in the other binaries, then only the lines that decide something.

    condense.py <functions.tsv> <status> <dec_all.c> <out dir> [<name>=<dec_all.c> ...]
    condense.py show <out dir> <characters> <ea>...

Written to <out dir>:
  match.tsv   ea, kind (exact, near), share of common lines, binary and address of the closest function
  twins.txt   near twins (0.8 and up): the deciding lines only one side has
  read.txt    the rest: comparisons, bit tests, float constants, strings, on one line per function
  facts.txt   the rest as bare numbers and strings without those its closest function has, `!` = not in this repo's sources

A condensed line can hide a change in the order of calls: this finds changed numbers, conditions and strings, it is no line by line reading.
wallpaperui 2.9.74 against resourcecompiler64, wallpaper64 and resourceutil64: 2464 functions in about half a minute.
"""
import collections
import csv
import glob
import os
import re
import sys

from carry_notes import bodies, shape
from logic_diff import lines, reduced

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
SOURCES = ('src/WallpaperEngine/Editor/*', 'src/editor/*', 'src/WallpaperEngine/Data/**/*.*',
           'src/WallpaperEngine/Render/**/*.*', 'src/WallpaperEngine/Scripting/**/*.*')
TWIN = 0.8
RELATED = 0.4

STL_NOISE = re.compile(
    r'& 1[u)]* ?\||\) ?& 1 \||>> 1\)\)|== 0x[0-9A-F]{12,}|[<>]=? ?(7|8|0xF|0x1F)u?(LL|i64)?\b|\+ 39|= &(off|unk)_|&= 1u|'
    r'0x[0-9A-F]{14,}|cstr_|vftable|0x1FFF|0x7FFF|0x3FFF|0xFFFFFFFFFFFFFF|- 8LL|\bAlloc|0x1000\b|__fastfail|\+ 25\)|'
    r'_InterlockedE|\+ 8\) == 6|\+ 8\) == 7|LODWORD\(v\d+\) = 0')
DECIDES = re.compile(
    r'\d\.\d|[<>]=?(?!>)|==|!=|(?<!&)&(?!&) ?(0x|\d)|(?<!\|)\|(?!\|)|fmod|sqrt|_mm_(add|sub|mul|div|max|min|cmp)|"')
PLAIN_COMPARE = re.compile(r'^(if|while|else if|for) \( !?[va]\d+ ([!=]=|[<>]=?) [va]\d+ \)$')
CASTS = re.compile(
    r'\((?:const |unsigned |signed )*(?:__int64|__int128|__m128i?|int|char|float|double|__int8|__int16|_?[A-Z][A-Z]*WORD|'
    r'_BYTE|BYTE|_?WORD|void|LPVOID|size_t|unsigned|bool)[ *]*\)')
LOOP_NOISE = re.compile(
    r'_Xlen|json_value\.cpp|^for \( ?\w+ = \*?\w+; ?\w+ [!=<]= ?\*?\w+; [^;]*\)$|'
    r'^(if|while) \( ?!?\*?\(?\w+( \+ \d+)?\)? [!=]= \*?\(?\w+(\[\d+\])?( \+ \d+)?\)? ?\);?$|'
    r'^\w+ = \*?\(?\w+( \+ \d+)?\)? [!=]= \*?\(?\w+( \+ \d+)?\)?;$|- 6 <= 1 &&|== 6 \|\| \(?.*== 7|\+ 56\) [!=]= 7|\+ 39 |'
    r'< 0x16\b|\| 0xF|0xFFFFFFFFFFFFFFE0|\?\?|^while \( v\d+ < v\d+ \);?$|if \( v\d+ [<>]=? v\d+ \)$|== 0x492|'
    r'0xAAAAAAAAAAAAAAA|0x924924|^for \( ;')
NUMBER = r'-?(?:0x[0-9A-F]+|\d+\.\d+(?:e[-+]?\d+)?|\d+)'
COMMON = {'0', '1', '-1', '2', '6', '7', '8', '15', '16', '31', '39', '4096', '2147483647', '4294967295'}


def without_convention(text):
    head, _, rest = text.partition('\n')
    return re.sub(r'__(fastcall|cdecl|stdcall)', '', rest or head)


def counted(text):
    return collections.Counter(reduced(line) for _, line in lines(text))


def match(new, eas, others):
    exact, bags, holders = {}, {}, collections.defaultdict(list)
    for name, functions in others.items():
        for ea, text in functions.items():
            key = (name, ea)
            exact.setdefault(shape(without_convention(text)), key)
            bag = counted(text)
            if sum(bag.values()) >= 4:
                bags[key] = bag
                for line in bag:
                    holders[line].append(key)

    found = {}
    for ea in eas:
        same = exact.get(shape(without_convention(new[ea])))
        if same:
            found[ea] = ('exact', 1.0) + same
            continue
        mine = counted(new[ea])
        votes = collections.Counter()
        for line, count in mine.items():
            if len(holders.get(line, ())) <= 300:
                for key in holders.get(line, ()):
                    votes[key] += min(count, bags[key][line])
        best = (0, ('-', '-'))
        for key, _ in votes.most_common(8):
            common = sum(min(count, bags[key][line]) for line, count in mine.items())
            share = 2 * common / (sum(mine.values()) + sum(bags[key].values()))
            if share > best[0]:
                best = (share, key)
        found[ea] = ('near', best[0]) + best[1]
    return found


def deciding(text):
    out = []
    for _, line in lines(text):
        if not DECIDES.search(re.sub(r'->|\(\w+[ *]*\)', '', line)) or STL_NOISE.search(line) or PLAIN_COMPARE.match(line):
            continue
        if not LOOP_NOISE.search(CASTS.sub('', line)):
            out.append(line)
    return out


def short(line):
    line = re.sub(r'\bsub_180([0-9A-F]+)', r's\1', CASTS.sub('', line))
    line = re.sub(r's31(?:6FD0|7320)\(([^,]*), (L?"[^"]*"), ""\)', r'J(\1,\2)', line)
    line = re.sub(r'\(\*\(\*(\w+)[^)]*\)\)', 'VT', line)
    return re.sub(r'\b(LL|i64|u)\b', '', line)[:210]


def joined(found):
    out, last, seen = [], None, collections.Counter()
    for line in map(short, found):
        kind = re.sub(r'\bv\d+\b', 'v', line)
        if line == last:
            continue
        last = line
        seen[kind] += 1
        if seen[kind] <= 3 or 'J(' not in line:
            out.append(line)
    return ' | '.join(out)


def only_in(found, surplus):
    surplus, out = surplus.copy(), []
    for line in found:
        if surplus[reduced(line)] > 0:
            surplus[reduced(line)] -= 1
            out.append(line)
    return joined(out)


def plain(number):
    try:
        return '%.7g' % (int(number, 16) if 'x' in number else float(number))
    except ValueError:
        return number


def facts(text):
    out = []
    for _, line in lines(text):
        if STL_NOISE.search(line):
            continue
        line = CASTS.sub('', line)
        out += ['"%s"' % s[:70] for s in re.findall(r'"((?:[^"\\]|\\.)*)"', line)
                if len(s) > 1 and 'json' not in s.lower()[:4] and 'D:\\\\' not in s]
        line = re.sub(r'\[[^\]]*\]', '', re.sub(r'"(?:[^"\\]|\\.)*"', '', line))
        line = re.sub(r'[+-] ?(?:0x)?[0-9A-F]+(?:LL|u)*(?=[),]| [)=<>!&|*/+-])(?!\.)', '', line)
        for sign, number in re.findall(r'([<>]=?|[!=]=|&|\||[*/+-]|\bfm\w+\(|, ) ?\(?(' + NUMBER + r')(?:LL|i64|u|f)*\b(?!\.)', line):
            value = plain(number)
            if '.' not in number and (sign in ('*', '/', '+', '-', ', ') or value in ('0', '1')
                                      or (value in COMMON and sign not in ('<', '<=', '>', '>='))):
                continue
            if value not in ('3.402823e+38', '2.139095e+09'):
                out.append(sign.strip(' (') + value)
        out += ['=' + plain(n) for n in re.findall(r'(?<![<>=!&|*/+-]) (-?\d+\.\d+)', line) if plain(n) not in ('0', '1')]
    return out


def sources():
    text = ''.join(open(path, errors='replace').read() for pattern in SOURCES
                   for path in glob.glob(os.path.join(ROOT, pattern), recursive=True) if os.path.isfile(path))
    return (set(re.findall(r'"((?:[^"\\\n]|\\.)*)"', text)),
            {plain(n) for n in re.findall(r'(?<![\w.])' + NUMBER, text)})


def show(folder, characters, eas):
    with open(os.path.join(folder, 'read.txt')) as f:
        blocks = {block.split(' ', 1)[0].lstrip('@'): block for block in f.read().split('\n@')}
    for ea in eas:
        print('@' + blocks.get(ea, ea + ' has no deciding line or a twin').lstrip('@')[:characters] + '\n')


def main():
    if len(sys.argv) >= 5 and sys.argv[1] == 'show':
        show(sys.argv[2], int(sys.argv[3]), sys.argv[4:])
        return
    if len(sys.argv) < 5:
        sys.exit(__doc__)
    table, status, decompile, folder = sys.argv[1:5]
    others = {name: bodies(path) for name, path in (a.split('=', 1) for a in sys.argv[5:])}
    new = bodies(decompile)
    with open(table) as f:
        eas = [r['ea'] for r in csv.DictReader(f, delimiter='\t', quoting=csv.QUOTE_NONE) if r['status'] == status]
    os.makedirs(folder, exist_ok=True)
    known_strings, known_numbers = sources()
    count = collections.Counter()
    out = {name: open(os.path.join(folder, name), 'w') for name in ('match.tsv', 'twins.txt', 'read.txt', 'facts.txt')}

    for ea, (kind, share, name, other) in sorted(match(new, eas, others).items()):
        out['match.tsv'].write('%s\t%s\t%.3f\t%s\t%s\n' % (ea, kind, share, name, other))
        if kind == 'exact':
            count['exact'] += 1
            continue
        found = deciding(new[ea])
        if share >= TWIN:
            theirs = deciding(others[name][other])
            a, b = (collections.Counter(map(reduced, part)) for part in (theirs, found))
            gone, added = only_in(theirs, a - b), only_in(found, b - a)
            count['twin, differs' if gone or added else 'twin, same decisions'] += 1
            if gone or added:
                out['twins.txt'].write('\n@%s %s:%s %.2f\n- %s\n+ %s\n' % (ea, name, other, share, gone, added))
            continue
        count['read' if found else 'no deciding line'] += 1
        if found:
            out['read.txt'].write('\n@%s #%d\n%s\n' % (ea, new[ea].count('\n'), joined(found)))
        theirs = set(facts(others[name][other])) if share >= RELATED else set()
        left = []
        for fact in dict.fromkeys(facts(new[ea])):
            if fact in theirs:
                continue
            known = fact[1:-1] in known_strings if fact[0] == '"' else re.sub(r'^[^\d.-]+(?=-?[\d.])', '', fact) in known_numbers
            left.append(fact if known else fact + '!')
        if left:
            count['with facts'] += 1
            out['facts.txt'].write('@%s %s\n' % (ea, ' '.join(left)))

    for f in out.values():
        f.close()
    print(', '.join('%s %d' % item for item in count.items()))


if __name__ == '__main__':
    main()

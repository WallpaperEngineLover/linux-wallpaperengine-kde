#!/usr/bin/env python3
"""Functions of a decompile as short nested text: blocks kept as { }, containers, string frees and JSON moves dropped.

    flow.py <dec_all.c> <ea>[:<from>-<to>]...
    flow.py <dec_all.c> --list <list.tsv> <group prefix> <binary> <budget>     the next unread rows of the list

Unlike compact.py a branch keeps its braces, so what a line depends on can be read here. The JSON names are those of wallpaperui 2.9.74.
"""
import csv
import re
import sys

from carry_notes import bodies
from compact import CASTS, NAME

DROP = re.compile(
    r'sub_180079550|sub_1807D5430|sub_180316F00|sub_180315420|sub_180315180|json_value\.cpp|__fastfail|_Xlen|sub_180318F20|sub_180DA7CB0|sub_180DA8428'
    r'|sub_18000FBA0|sub_180079A10|0x100000001B3|0xCBF29|^LABEL_\d+:$|^break;|^continue;$|^LOBYTE\(\w+(\[\d+\])?\) = 0;$|= nullptr;$|^\w+(\[\d+\])? = 0u?;$|^\w+(\[\d+\])?(\.\w+)? = (15|7);$'
    r'|^\*\((_QWORD|_BYTE|_DWORD|_OWORD|_WORD) \*\)\(\w+ \+ (16|24|32)\) = 0;$|^\*\((_QWORD|_BYTE|_DWORD|_OWORD|_WORD) \*\)&?\w+(\[\d+\])? = 0;$|^&= ~|^\w+ = \*\((_QWORD|LPVOID|char \*\*\*?|void \*\*|__int64)[ *]*\)\(\w+ \+ (16|24|32)\);$|^\w+ &= ~\w+;$'
    r'|^\w+ = [^;=]{0,60} - 8(LL)?\)*;$|^\w+ = \*\(\([^;]*- 1\);$|^return;$|^(LOBYTE|BYTE8|DWORD2)\(\w+\) (= [1-7]|&= ~0x100u|\|= 0x100u);$|^\w+ (\|= 0x100u|= \w+ & 0xFFFFFEFF);$|&off_181157390|sub_1800791F0')


NAME.update({
    '180E22680': 'strlen', '180E222E0': 'memcmp', '180E21EA0': 'memset', '180E217F0': 'memcpy', '180E22570': 'strcmp', '18012CCE0': 'REPLY', '18012D010': 'REPLYERR', '18012D200': 'REPLYF',
    '180228370': 'lockScene', '1802283F0': 'unlockScene', '18023D2E0': 'applyObject', '18010F020': 'editorOf', '180316B20': 'arg', '180315060': 'jnew', '1803159D0': 'asString', '180316060': 'asBool',
    '180078C30': 'str', '180052400': 'strassign', '180074B60': 'strcat', '180078FB0': 'pathcopy', '18000FC10': 'dump', '180DA70B0': 'strtol', '18000E460': 'pathstr', '18000E230': 'pathjoin', '18000F310': 'exists',
    '18012C740': 'EMIT', '18012C5B0': 'EMITF', '18032F140': 'WARN', '1800796C0': 'alloc', '180073080': 'fileStatus'})


def tree(text):
    lines = [line.strip() for line in text.split('\n')]
    start = lines.index('{') if '{' in lines else 0
    head = ' '.join(lines[:start])
    body = lines[start + 1:]
    if '' in body and re.match(r'^[\w:]+ .*;( //.*)?$', body[0]):
        body = body[body.index('') + 1:]
    joined = []
    for line in body:
        if not line or line.startswith('//'):
            continue
        line = re.sub(r'\s+//.*$', '', line)
        whole = line in '{}' or line[-1] in ';:' or line in ('else', 'do') or re.match(r'^(if|while|for|else if|switch) \(.*\)$', line) and line.count('(') == line.count(')')
        if joined and joined[-1][1]:
            joined[-1] = (joined[-1][0] + ' ' + line, not (line[-1] == ';' or (joined[-1][0] + line).count('(') == (joined[-1][0] + line).count(')')))
        else:
            joined.append((line, not whole))
    root, stack = [], []
    current = root
    for line, _ in joined:
        if line == '{':
            block = []
            current.append(block)
            stack.append(current)
            current = block
        elif line.startswith('}'):
            if stack:
                current = stack.pop()
        else:
            current.append(line)
    return head, root


def prune(block):
    kept, i = [], 0
    while i < len(block):
        item = block[i]
        if isinstance(item, list):
            inner = prune(item)
            if inner:
                kept.append(inner)
            i += 1
            continue
        control = re.match(r'^(if|else|while|for|do|switch)\b', item) and not item.endswith(';')
        if control:
            if re.search(r'>= 0x1000 \)$|^while \( !\*\(_BYTE \*\)\(\*\(_QWORD \*\)\(\w+ \+ 8(LL)?\) \+ 24LL\) \)$', item):
                i += 2 if i + 1 < len(block) and not isinstance(block[i + 1], list) and block[i + 1].endswith(';') or i + 1 < len(block) and isinstance(block[i + 1], list) else 1
                continue
            if isinstance(block[i + 1] if i + 1 < len(block) else None, list) and (
                item == 'while ( 1 )' and ('nan(ind)' in str(block[i + 1]) or "= 32;'" in str(block[i + 1]) and len(str(block[i + 1])) < 900)):
                kept.append('FORMATVEC;')
                i += 2
                continue
            following = block[i + 1] if i + 1 < len(block) else None
            if isinstance(following, list):
                if item.startswith('switch') and 'json_value.cpp' in str(following):
                    i += 2
                    continue
                inner = prune(following)
            elif following is not None and re.match(r'^(if|else|while|for|do|switch)\b', following):
                rest = prune(block[i + 1:i + 3])
                inner = rest
                i += 1
            else:
                inner = prune([following]) if following is not None else []
            if inner:
                kept += [item, inner]
            elif item == 'else' or not re.search(r'sub_|\+\+|--| = ', item):
                pass
            else:
                kept.append(item + ';')
            i += 2
            continue
        jump = re.match(r'^goto (LABEL_\d+);', item)
        if jump or not DROP.search(item):
            kept.append(item)
        elif re.match(r'^LABEL', item):
            kept.append(item)
        i += 1
    return kept


def text_of(block):
    return ' '.join('{' + text_of(item) + '}' if isinstance(item, list) else item for item in block)


def block_end(line, start):
    depth = 0
    for i in range(start, len(line)):
        depth += (line[i] == '{') - (line[i] == '}')
        if depth == 0:
            return i + 1
    return len(line)


SHAPES = [
    (re.compile(r'v\d+=(\w+)\[2\];if\((?:v\d+\[25\]|\*\(\1\+25\))\) \{for|(\w+)=\w+\[2\];if\(\w+\[25\]\) \{for'), 'NEXT;', 2),
    (re.compile(r'if\(\(?\*?\(?\w+(?:\+\d+\))?(?:==6\|\|\*?\(?\w+(?:\+\d+\))?==7|-6\)?<=1)\)?&&(?:\*\w+|\(\w+=\*\w+\)!=nullptr)\) \{'), 'ITER;', 2),
    (re.compile(r'if\(\w+>0xFu?\) \{v\d+=\w+\|0xF;if'), 'STRCOPY;', 2),
    (re.compile(r'if\([^{}]{1,40}==0x[0-9A-F]{12,16}\) \{s_D186C0'), 'HASHFULL;', 1),
    (re.compile(r'if\(\(v\d+/v\d+\)<=[^{}]{1,30}\) \{'), 'REHASH;', 2),
    (re.compile(r'if\(!\w+\) \{s_078CE0\('), '', 1),
    (re.compile(r'if\(\w+(?:\[3\]|->m128i_i64\[1\]|\[1\]\.m128i_i64\[1\]|\.m128i_i64\[1\])?>0xF(?:uLL|u|LL)?\) \{\w+=[^;{}]*;\}'), '', 1),
    (re.compile(r'if\(\*\([^{}]{1,24}\)>0xFu?\) \{\w+=[^;{}]*;\}'), '', 1),
    (re.compile(r'if\([^{}]{1,40}>\(?(?:LPVOID\))?0xFu?\) \{s_079510\('), '', 1),
]


def collapse(line):
    for shape, name, most in SHAPES:
        at = 0
        while True:
            hit = shape.search(line, at)
            if not hit:
                break
            end = block_end(line, line.index('{', hit.start()))
            if most > 1 and line.startswith(' else {', end):
                end = block_end(line, end + 6)
            line = line[:hit.start()] + name + line[end:].lstrip()
            at = hit.start() + len(name)
    line = re.sub(r'v\d+&\(0x100000001B3\*\([^;{}]*0xCBF29CE484222325\)*\)?|\(?0x100000001B3\*\([^;{}]*0xCBF29CE484222325\)*', 'HASH', line)
    return re.sub(r'v\d+=(?:v\d+|\*\(\w+\+(?:16|24|32)\));(?=v\d+=(?:v\d+|\*\(\w+\+(?:16|24|32)\));)', '', line)


def flow(source):
    head, root = tree(source)
    line = text_of(prune(root))
    line = re.sub(r'if \( v\d+(\.m128i_i64\[1\])? > 0?x?[7F]u?(LL|uLL)? \) \{\w+(\[0\])? = [^;{}]*;\} ?', '', line)
    line = re.sub(r'v\d+ = new\(16\);(?: ?[^;{}]*;){0,3}? ?v\d+ = new\(88\);(?: ?[^;{}]*(?:\+ \d+|\b)\)? = [^;{}]*;){3,7}', 'NEWOBJ;', line)
    used = set(re.findall(r'goto (LABEL_\d+)', line))
    line = re.sub(r'(LABEL_\d+): ?', lambda m: m[0] if m[1] in used else '', line)
    line = re.sub(r'\(\*\((?:[^()]|\([^()]*\))*\(__fastcall \*\*\)(?:\((?:[^()]|\([^()]*\))*\))?\)\(\*(?:\([^()]*\))?(\w+) \+ (\d+)(?:LL)?\)\)', r'\1->vf\2', line)
    for _ in range(2):
        line = CASTS.sub('', line)
    line = re.sub(r'sub_([0-9A-F]{9})', lambda m: NAME.get(m[1], 's_' + m[1][3:]), line)
    line = re.sub(r'(\w+) = (find\([^;{}]*\)); if \( !\1 \) \{\1 = NULLJ\([^;]*\);\}', r'\1 = \2;', line)
    line = re.sub(r', &?(unk_\w+|""|0)\)', ')', line)
    line = re.sub(r'(\d)(LL|uLL|u|i64)\b', r'\1', line)
    line = re.sub(r' ([-+*/=<>|&]{1,2}|[!<>=]=) ', r'\1', line)
    line = re.sub(r'\b(if|while|switch) \( ', r'\1(', line).replace(' )', ')').replace('{ ', '{').replace('; ', ';')
    arguments = re.search(r'\((.*)\)', head)
    return CASTS.sub('', '(' + ' '.join(arguments[1].split()) + ')' if arguments else ''), collapse(re.sub(r'\s+', ' ', line))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    functions = bodies(sys.argv[1])
    wanted = sys.argv[2:]
    if wanted[0] == '--list':
        rows = [r for r in csv.reader(open(wanted[1]), delimiter='\t') if r[0].startswith(wanted[2]) and r[1] == wanted[3] and not r[4]]
        budget, wanted = int(wanted[4]), []
        for row in rows:
            wanted.append(row[2])
            budget -= len(flow(functions[row[2]])[1])
            if budget < 0:
                break
    for item in wanted:
        ea, _, part = item.partition(':')
        first, last = map(int, part.split('-')) if part else (0, 10 ** 9)
        head, line = flow(functions[ea.lower()])
        print('##', ea, len(line), re.sub(r'__int64|unsigned ', '', head))
        print(line[first:last])


if __name__ == '__main__':
    main()

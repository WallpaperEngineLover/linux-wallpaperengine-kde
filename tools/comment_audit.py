#!/usr/bin/env python3
"""comment_audit.py <old tree.tar|dir> <new tree dir> [--ext ...] - the comments of the new tree that the old tree does not have.

The comment rule (comments are absent by default and must earn their place) was applied to a whole tree once; this lists what came
after it, so only the new comments get judged again. A comment counts as old when its normalised text (markers and whitespace
stripped) exists anywhere in the old tree, so moved code does not show up. Prints `path:first-last: text` per new comment block,
`--stats` only counts them. C/C++ and TS/TSX comments (// and /* */), and full-line `#` comments of sh, py and cmake files."""
import argparse
import io
import re
import sys
import tarfile
from pathlib import Path

C_EXT = {'.cpp', '.h', '.hpp', '.cc', '.c'}
TS_EXT = {'.ts', '.tsx'}
HASH_EXT = {'.sh', '.py', '.cmake'}
HASH_NAMES = {'CMakeLists.txt'}
SKIP = ('/External/', '/node_modules/', '/reports/', '/dist/', '/out/', '/build', '/.git/')


def normal(text):
    return re.sub(r'\s+', ' ', text).strip().lower()


def c_comments(source, typescript):
    """(first line, last line, text) of every comment block, adjacent // lines join into one block"""
    blocks = []
    i, line, n = 0, 1, len(source)
    last_line_comment = None

    def add_line_comment(start_line, text):
        nonlocal last_line_comment
        if last_line_comment and last_line_comment[1] == start_line - 1:
            last_line_comment[1] = start_line
            last_line_comment[2] += ' ' + text
        else:
            last_line_comment = [start_line, start_line, text]
            blocks.append(last_line_comment)

    while i < n:
        c = source[i]
        if c == '\n':
            line += 1
            i += 1
        elif source.startswith('//', i):
            j = source.find('\n', i)
            j = n if j < 0 else j
            add_line_comment(line, source[i + 2:j])
            i = j
        elif source.startswith('/*', i):
            j = source.find('*/', i + 2)
            j = n if j < 0 else j + 2
            text = source[i + 2:j - 2]
            blocks.append([line, line + source.count('\n', i, j), text])
            line += source.count('\n', i, j)
            i = j
        elif c == '"' or (c == "'" and not (i > 0 and source[i - 1].isalnum())) or (typescript and c == '`'):
            if not typescript and c == '"' and i > 0 and source[i - 1] == 'R' and i + 1 < n:
                m = re.match(r'"([^(\s]{0,16})\(', source[i:])
                if m:
                    end = source.find(')' + m.group(1) + '"', i)
                    end = n if end < 0 else end + len(m.group(1)) + 2
                    line += source.count('\n', i, end)
                    i = end
                    continue
            quote = c
            i += 1
            while i < n and source[i] != quote:
                if source[i] == '\\':
                    i += 1
                if i < n and source[i] == '\n':
                    line += 1
                    if quote != '`':
                        break
                i += 1
            i += 1
        else:
            i += 1
    return [tuple(b) for b in blocks]


def hash_comments(source):
    blocks = []
    last = None
    for number, text in enumerate(source.splitlines(), 1):
        stripped = text.strip()
        if stripped.startswith('#') and not stripped.startswith('#!') and not re.match(r'#\s*(include|define|if|endif|else|pragma|undef)', stripped):
            body = stripped.lstrip('#')
            if last and last[1] == number - 1:
                last[1] = number
                last[2] += ' ' + body
            else:
                last = [number, number, body]
                blocks.append(last)
    return [tuple(b) for b in blocks]


def comments_of(path, data):
    name = Path(path).name
    suffix = Path(path).suffix
    try:
        source = data.decode('utf-8')
    except UnicodeDecodeError:
        return []
    if suffix in C_EXT:
        return c_comments(source, False)
    if suffix in TS_EXT:
        return c_comments(source, True)
    if suffix in HASH_EXT or name in HASH_NAMES:
        return hash_comments(source)
    return []


def walk_old(old):
    if Path(old).is_dir():
        for p in Path(old).rglob('*'):
            if p.is_file():
                yield str(p.relative_to(old)), p.read_bytes()
    else:
        with tarfile.open(old) as tar:
            for member in tar:
                if member.isfile():
                    yield member.name.lstrip('./'), tar.extractfile(member).read()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('old')
    parser.add_argument('new')
    parser.add_argument('--stats', action='store_true')
    args = parser.parse_args()
    old_texts = set()
    for path, data in walk_old(args.old):
        if any(s in '/' + path for s in SKIP):
            continue
        for _, _, text in comments_of(path, data):
            old_texts.add(normal(text))
    total = fresh = 0
    per_file = {}
    root = Path(args.new)
    for p in sorted(root.rglob('*')):
        if not p.is_file() or any(s in '/' + str(p.relative_to(root)) for s in SKIP):
            continue
        for first, last, text in comments_of(str(p), p.read_bytes()):
            total += 1
            if normal(text) not in old_texts:
                fresh += 1
                per_file.setdefault(str(p.relative_to(root)), []).append((first, last, re.sub(r'\s+', ' ', text).strip()))
    if args.stats:
        print(f'{total} comment blocks, {fresh} not in the old tree, in {len(per_file)} files')
        return
    for path, items in per_file.items():
        for first, last, text in items:
            print(f'{path}:{first}-{last}: {text}')
    print(f'{total} comment blocks, {fresh} not in the old tree, in {len(per_file)} files', file=sys.stderr)


if __name__ == '__main__':
    main()

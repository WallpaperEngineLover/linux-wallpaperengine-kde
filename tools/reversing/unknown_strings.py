#!/usr/bin/env python3
"""unknown_strings.py <decompile folder>... [--old <dec_all.c>] [--notes <file>] [--status <text>]: strings of a decompiled binary that neither the
older build (--old), nor this repository's sources, nor the notes know, by function: what a new version may do that nobody looked at.
A folder holds dec_all.c (functions start with `//// 0x<address>`) and may hold classify/functions.tsv, whose status is printed and
filtered with --status.
"""
import argparse
import collections
import os
import re
import subprocess

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
# character constants first, a '"' would open a string otherwise
LITERAL = re.compile(r"'(?:\\.|[^'\\])'|\"((?:[^\"\\\n]|\\.)*)\"")


def read(path):
    with open(path, errors='replace') as f:
        return f.read()


def strings(text):
    return [s for s in LITERAL.findall(text) if len(s) > 2]


def known_text(notes):
    listed = subprocess.run(['git', '-C', ROOT, 'ls-files', '-co', '--exclude-standard', 'src/WallpaperEngine', 'src/editor', 'src/editor_tool.cpp', 'docs'],
                            capture_output=True, text=True).stdout.split('\n')
    paths = [os.path.join(ROOT, p) for p in listed if p]
    return ''.join(read(p) for p in paths + notes if os.path.isfile(p) and os.path.getsize(p) < 3e6)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folders', nargs='+')
    parser.add_argument('--old', action='append', default=[])
    parser.add_argument('--notes', action='append', default=[])
    parser.add_argument('--status', default='')
    options = parser.parse_args()
    old = {s for path in options.old for s in strings(read(path))}
    known = known_text(options.notes)

    for folder in options.folders:
        status = {}
        table = folder + '/classify/functions.tsv'
        if os.path.exists(table):
            for line in read(table).splitlines()[1:]:
                row = line.split('\t')
                status[row[0].lower()] = row[4]
        found = collections.OrderedDict()
        seen = set()
        for match in re.finditer(r'^//// (?:0x)?(\w+).*?(?=^//// |\Z)', read(folder + '/dec_all.c'), re.M | re.S):
            address = match.group(1).lower()
            if options.status not in status.get(address, ''):
                continue
            for text in strings(match.group(0)):
                if text not in seen and text not in old and text not in known:
                    seen.add(text)
                    found.setdefault(address, []).append(text)
        print('%s: %d strings in %d functions' % (folder, len(seen), len(found)))
        for address, texts in found.items():
            print(address, status.get(address, '?'), ' | '.join(t[:80] for t in texts)[:300])


if __name__ == '__main__':
    main()

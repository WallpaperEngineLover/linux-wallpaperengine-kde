#!/usr/bin/env python3
"""Compiles every translation unit of a build with some of its -D defines taken away, -fsyntax-only.

For the optional parts that a configure turns off on machines without the library (ENABLE_WAYLAND, ENABLE_X11,
ENABLE_KDE_FEATURES): the code under the #ifdefs has to keep compiling the other way round too, and a full build
of each combination costs an hour. Syntax only is a few minutes.

usage: tools/syntax_without_defines.py <build dir> <DEFINE>[,<DEFINE>...] [--jobs N] [--filter substring] [--skip a,b]
Files CMake leaves out of such a configure (WAYLAND_SOURCES without Wayland, the KDE ones without the KDE integration)
fail by design: name them with --skip. Exit code 0 when every file compiled.
"""
import argparse
import json
import re
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('build')
    parser.add_argument('defines', help='comma separated names to leave out')
    parser.add_argument('--jobs', type=int, default=2)
    parser.add_argument('--filter', default='src/WallpaperEngine/')
    parser.add_argument('--skip', default='', help='comma separated path parts of files the configure does not build')
    options = parser.parse_args()

    drop = set(options.defines.split(','))
    entries = json.load(open(f'{options.build}/compile_commands.json'))
    seen = set()
    work = []

    for entry in entries:
        path = entry['file']
        if options.filter not in path or path in seen or not path.endswith('.cpp'):
            continue
        if any(part and part in path for part in options.skip.split(',')):
            continue
        if not any(re.search(rf'-D{name}\b', entry['command']) for name in drop):
            continue
        seen.add(path)
        words = shlex.split(entry['command'])
        kept = []
        skip = False
        for index, word in enumerate(words):
            if skip:
                skip = False
                continue
            if word == '-o' or word == '-c':
                skip = word == '-o'
                continue
            if word.startswith('-D') and word[2:].split('=')[0] in drop:
                continue
            kept.append(word)
        work.append((path, kept + ['-fsyntax-only'], entry['directory']))

    if not work:
        sys.exit(f'no file of {options.build} is built with {" or ".join(sorted(drop))}')

    def compile_one(item):
        path, command, directory = item
        done = subprocess.run(command, cwd=directory, capture_output=True, text=True)
        return path, done.returncode, done.stderr

    failures = 0
    with ThreadPoolExecutor(options.jobs) as pool:
        for path, code, errors in pool.map(compile_one, work):
            if code != 0:
                failures += 1
                print(f'FAIL {path}')
                print('\n'.join(line for line in errors.splitlines() if 'error' in line)[:1500] + '\n')

    print(f'{len(work)} files, {failures} failed (without {", ".join(sorted(drop))})')
    return 1 if failures else 0


sys.exit(main())

#!/usr/bin/env python3
"""Damages files the editor imports and runs lwe-editor-tool over them: a crash, a hang, too much memory or a sanitizer
report is printed once per kind and the file kept.

    editor_files.py <lwe-editor-tool> fbx|psd|exr <runs> <first seed> <good file>...

Use the ASan + UBSan build (build-asan). The kept files are <kind>_<seed> in the working directory.
"""
import os
import pathlib
import random
import re
import resource
import shutil
import subprocess
import sys

NUMBERS = [b'0', b'-1', b'1', b'2147483647', b'-2147483648', b'4294967295', b'9223372036854775807', b'1e30', b'-1e30', b'1e-30', b'99999']
WORDS = [b'\xff\xff\xff\xff', b'\0\0\0\0', b'\xff\xff\xff\x7f', b'\0\0\0\x80', b'\x01\0\0\0', b'\0\0\0\x01']
COMMANDS = {
    'fbx': [['fbxscene', '{in}'], ['fbx2obj', '{in}'], ['skelmdl', '{in}', '{out}', 'materials/x'], ['obj', '{in}', '{out}', 'materials/x']],
    'psd': [['psd', '{in}', '{out}_dir']],
    'exr': [['exr2raw', '{in}', '{out}']],
}
ENV = dict(os.environ, UBSAN_OPTIONS='print_stacktrace=1',
           ASAN_OPTIONS='detect_leaks=0:hard_rss_limit_mb=4000:allocator_may_return_null=1:max_allocation_size_mb=3000')


def damage_text(rng, data):
    places = [found.span() for found in re.finditer(rb'-?\d+(\.\d+)?', data)]
    if places and rng.random() < 0.5:
        begin, end = rng.choice(places)
        data[begin:end] = rng.choice(NUMBERS) if rng.random() < 0.6 else data[slice(*rng.choice(places))]
        return data
    lines = data.split(b'\n')
    at, count = rng.randrange(len(lines)), rng.randint(1, 6)
    if rng.random() < 0.5:
        del lines[at:at + count]
    else:
        to = rng.randrange(len(lines))
        lines[to:to] = lines[at:at + count]
    return bytearray(b'\n'.join(lines))


def damage_bytes(rng, data):
    at, way = rng.randrange(len(data)), rng.randint(0, 4)
    if way == 0:
        data[at] = rng.randint(0, 255)
    elif way == 1:
        data[at:at + 4] = rng.choice(WORDS)
    elif way == 2:
        data[at] ^= 1 << rng.randint(0, 7)
    elif way == 3:
        del data[at:at + rng.randint(1, 64)]
    else:
        source, count = rng.randrange(len(data)), rng.randint(1, 64)
        data[at:at + count] = data[source:source + count]
    return data


def damaged(rng, kind, data):
    text = kind == 'fbx' and not data.startswith(b'Kaydara')
    data = bytearray(data)
    for _ in range(rng.choice((1, 1, 2, 3, 6))):
        data = damage_text(rng, data) if text and rng.random() < 0.85 else damage_bytes(rng, data)
    return bytes(data)


def problem(command):
    try:
        ran = subprocess.run(command, env=ENV, capture_output=True, timeout=60)
    except subprocess.TimeoutExpired:
        return 'hangs', ''
    lines = ran.stderr.decode(errors='replace').split('\n')
    reports = [line for line in lines if 'runtime error' in line or 'ERROR: ' in line or 'Assertion' in line]
    if ran.returncode in (0, 1) and not reports:
        return None
    frames = [line.strip() for line in lines if re.match(r'\s*#\d+ ', line) and 'WallpaperEngine' in line][:4]
    kind = re.sub(r'0x[0-9a-f]+|-?\d[\d.e+]*', 'N', reports[0]) if reports else f'exit {ran.returncode}'
    return kind, '\n    '.join(reports[:1] + frames)


def main():
    if len(sys.argv) < 6 or sys.argv[2] not in COMMANDS:
        sys.exit(__doc__)
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    tool, kind, runs, first = str(pathlib.Path(sys.argv[1]).resolve()), sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    good, found = [pathlib.Path(name).read_bytes() for name in sys.argv[5:]], {}
    source, target = pathlib.Path(f'fuzz_{os.getpid()}.{kind}'), f'fuzz_{os.getpid()}.out'
    for seed in range(first, first + runs):
        rng = random.Random(seed)
        source.write_bytes(damaged(rng, kind, rng.choice(good)))
        for command in COMMANDS[kind]:
            seen = problem([tool] + [part.replace('{in}', str(source)).replace('{out}', target) for part in command])
            if seen and (command[0], seen[0]) not in found:
                pathlib.Path(f'{kind}_{seed}').write_bytes(source.read_bytes())
                print(f'{kind}_{seed}: {command[0]} {seen[0]}\n    {seen[1]}', flush=True)
            if seen:
                found[(command[0], seen[0])] = found.get((command[0], seen[0]), 0) + 1
    source.unlink()
    shutil.rmtree(target + '_dir', ignore_errors=True)
    pathlib.Path(target).unlink(missing_ok=True)
    print(f'{runs} files, {sum(found.values())} problems')
    sys.exit(bool(found))


if __name__ == '__main__':
    main()

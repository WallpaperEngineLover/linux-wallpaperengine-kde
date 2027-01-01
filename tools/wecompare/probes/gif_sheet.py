#!/usr/bin/env python3
"""gif_sheet.py [work dir]: GIFs and image sequences as sprite sheets, the real resourcecompiler64.exe against
`lwe-editor-tool tex`, byte for byte. Frame counts and sizes for the grid and its padding (the mipmap block, as any other
texture), GIFs with uneven, zero and missing delays (every frame keeps its own, 0 stays 0, without a graphics control
block it is the one before). WE_INSTALL=we28 compares with 2.8.42, JOBS runs at a time.
"""
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.environ.get('LWE_EDITOR_TOOL', os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool'))
ENV = dict(os.environ, WE_PREFIX=os.environ.get('WE_PREFIX', os.path.expanduser('~/.local/share/we_live/wineprefix11')),
           WE_WINE=os.environ.get('WE_WINE', os.path.expanduser('~/.local/share/wine11/opt/wine-stable/bin/wine')))
CONTROL = rb'\x21\xf9\x04'


def frames(count, size):
    out = []
    for i in range(count):
        image = Image.new('RGB', size, ((40 * i) % 256, 80, (200 - 17 * i) % 256))
        ImageDraw.Draw(image).rectangle((i % 8, 2, i % 8 + 6, 9), fill=(255, (30 * i) % 256, 0))
        out.append(image)
    return out


def gif(path, count, size, delays=100):
    first, *rest = frames(count, size)
    first.save(path, save_all=True, append_images=rest, duration=delays, loop=0, disposal=1)


def without_control(path, index):
    data = open(path, 'rb').read()
    at = [m.start() for m in re.finditer(CONTROL, data)][index]
    open(path, 'wb').write(data[:at] + data[at + 8:])


def sequence(folder, count, size):
    os.makedirs(folder, exist_ok=True)
    names = ['f%02d.png' % i for i in range(count)]
    for name, image in zip(names, frames(count, size)):
        image.save(os.path.join(folder, name))
    open(os.path.join(folder, 'f00.tex-json'), 'w').write(
        '{"imagesequence": [%s], "frameduration": 0.1}' % ', '.join('"%s"' % name for name in names))
    return os.path.join(folder, 'f00.png')


def cases(work):
    for count in (2, 3, 5, 6, 7, 8, 9, 10, 12, 15):
        for size in ((64, 32), (30, 20)):
            name = '%d_%dx%d' % (count, *size)
            path = os.path.join(work, 'gif_' + name + '.gif')
            gif(path, count, size)
            yield path, 'gif_' + name
            yield sequence(os.path.join(work, 'seq_' + name), count, size), 'seq_' + name
    for name, delays in (('uneven', [100, 250, 40, 500]), ('fast', [20, 30, 20, 10]), ('zero', [0, 0, 0]), ('two', [1000, 70])):
        path = os.path.join(work, name + '.gif')
        gif(path, len(delays), (64, 32), delays)
        yield path, name
    for index in (0, 2):
        path = os.path.join(work, 'nocontrol%d.gif' % index)
        gif(path, 4, (64, 32), [100, 250, 40, 500])
        without_control(path, index)
        yield path, 'nocontrol%d' % index


def run(work, case):
    source, name = case
    real, mine = (os.path.join(work, name + end) for end in ('.real.tex', '.mine.tex'))
    for path in (real, mine):
        if os.path.exists(path):
            os.unlink(path)
    env = ENV if source.endswith('.gif') else dict(ENV, WE_COMPILE_SIBLINGS='1')
    subprocess.run([COMPILE, 'tex', source, real], env=env, capture_output=True, timeout=120)
    subprocess.run([TOOL, 'tex', source, mine], capture_output=True, timeout=60)
    if not (os.path.exists(real) and os.path.exists(mine)):
        return name, 'no output (real %s, ours %s)' % (os.path.exists(real), os.path.exists(mine))
    return name, 'identical' if open(real, 'rb').read() == open(mine, 'rb').read() else 'DIFFERS'


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_gifsheet')
    os.makedirs(work, exist_ok=True)
    todo = list(cases(work))
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        results = list(pool.map(lambda case: run(work, case), todo))
    for name, verdict in results:
        print('%-16s %s' % (name, verdict))
    print('%d of %d identical' % (sum(verdict == 'identical' for _, verdict in results), len(results)))


if __name__ == '__main__':
    main()

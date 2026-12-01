#!/usr/bin/env python3
"""make_cases.py <out dir> [count] [first seed]  - site sets of the glass shatter transition and the original's CreateVoronoiFacets answer

Each case is what wallpaper64's sub_14005CD80 draws from the CRT's rand(): n = int(r / 32767 * 11 + 35) (clamped to 45) sites,
y = 2 * (r / 32767) - 1 first and then x (two draws each). <out>/case<seed>.sites is the input (count, then x y per line, as the float
the original gets) and <out>/case<seed>.out what cloneextensions64.dll prints through voronoi_oracle.exe under Wine (bounds -1 -1 1 1).
Set WINE, WINEPREFIX, VORONOI_ORACLE (the exe from voronoi_oracle.c: python3 -m ziglang cc -target x86_64-windows-gnu) and
CLONE_DLL (cloneextensions64.dll of the install). Run the test with LWE_VORONOI_DIR=<out dir> tests "[.realvoronoi]".
"""
import os
import struct
import subprocess
import sys


def f32(value):
    return struct.unpack('f', struct.pack('f', value))[0]


class Crt:
    def __init__(self, seed):
        self.state = seed & 0xffffffff

    def rand(self):
        self.state = (self.state * 214013 + 2531011) & 0xffffffff
        return (self.state >> 16) & 0x7fff


def main():
    out = sys.argv[1]
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 60
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    os.makedirs(out, exist_ok=True)
    env = dict(os.environ, WINEDEBUG='-all', DISPLAY='', WAYLAND_DISPLAY='')
    for seed in range(first, first + count):
        crt = Crt(seed)
        n = min(45, max(35, int(f32(crt.rand() / 32767.0) * 11.0 + 35.0)))
        lines = [str(n)]
        for _ in range(n):
            y = f32(f32(crt.rand() / 32767.0) * 2.0 - 1.0)
            x = f32(f32(crt.rand() / 32767.0) * 2.0 - 1.0)
            lines.append('%.9g %.9g' % (x, y))
        sites = '\n'.join(lines) + '\n'
        open(os.path.join(out, 'case%d.sites' % seed), 'w').write(sites)
        run = subprocess.run([env['WINE'], env['VORONOI_ORACLE'], env['CLONE_DLL'], '-1', '-1', '1', '1'], input=sites,
                             capture_output=True, text=True, env=env, timeout=120)
        open(os.path.join(out, 'case%d.out' % seed), 'w').write(run.stdout)
        print(seed, n, run.stdout.split('\n')[0])


if __name__ == '__main__':
    main()

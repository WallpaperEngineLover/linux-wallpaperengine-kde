#!/usr/bin/env python3
"""screen_sampler.py <out dir> <seconds> <interval>  - the VM screen every <interval> seconds as 320x200 PNGs plus times.txt

qmp.py shots dumps full size PPMs as fast as QEMU makes them (11 GB for a ten second burst), this keeps only small pictures.
"""
import json
import os
import socket
import sys
import time

from PIL import Image


class QMP:
    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(path)
        self.f = self.s.makefile('rw')
        self.read()
        self.cmd('qmp_capabilities')

    def read(self):
        while True:
            msg = json.loads(self.f.readline())
            if 'event' not in msg:
                return msg

    def cmd(self, name, **args):
        self.f.write(json.dumps({'execute': name, 'arguments': args} if args else {'execute': name}) + '\n')
        self.f.flush()
        return self.read()


def main():
    out, seconds, interval = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
    os.makedirs(out, exist_ok=True)
    q = QMP(os.path.join(os.environ.get('WINVM', os.path.expanduser('~/.local/share/winvm')), 'run', 'qmp.sock'))
    dump = os.path.join(out, '_dump.ppm')
    start = time.monotonic()
    n = 0
    with open(os.path.join(out, 'times.txt'), 'w') as times:
        while time.monotonic() - start < seconds:
            t = time.monotonic() - start
            q.cmd('screendump', filename=dump)
            Image.open(dump).convert('RGB').resize((320, 200)).save(os.path.join(out, '%05d.png' % n))
            times.write('%d %.3f\n' % (n, t))
            n += 1
            time.sleep(max(0.0, interval - (time.monotonic() - start - t)))
    os.remove(dump)
    print('frames', n)


if __name__ == '__main__':
    main()

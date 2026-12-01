#!/usr/bin/env python3
"""alt_drag.py <button left|right> x1 y1 x2 y2 [w h]: Alt held while the pointer drags with that button (the real editor's orbit / pan of the displacement paint)."""
import os, sys, time
import json, socket


class QMP:
    # the small part of qmp.py needed here (qmp.py runs its command line on import)
    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(path)
        self.f = self.s.makefile('rw')
        self.read()
        self.cmd('qmp_capabilities')

    def read(self):
        while True:
            message = json.loads(self.f.readline())
            if 'event' not in message:
                return message

    def cmd(self, name, **args):
        self.f.write(json.dumps({'execute': name, 'arguments': args}) + '\n')
        self.f.flush()
        return self.read()


button = sys.argv[1]
x1, y1, x2, y2 = (float(a) for a in sys.argv[2:6])
w, h = (float(sys.argv[6]), float(sys.argv[7])) if len(sys.argv) > 7 else (1280.0, 800.0)
q = QMP(os.path.expanduser('~/.local/share/winvm/run/qmp.sock'))

def place(x, y):
    q.cmd('input-send-event', events=[{'type': 'abs', 'data': {'axis': 'x', 'value': round(x * 32767 / (w - 1))}},
                                      {'type': 'abs', 'data': {'axis': 'y', 'value': round(y * 32767 / (h - 1))}}])

def alt(down):
    q.cmd('input-send-event', events=[{'type': 'key', 'data': {'down': down, 'key': {'type': 'qcode', 'data': 'alt'}}}])

place(x1, y1); time.sleep(0.3)
alt(True); time.sleep(0.2)
q.cmd('input-send-event', events=[{'type': 'btn', 'data': {'down': True, 'button': button}}]); time.sleep(0.3)
for step in range(1, 13):
    place(x1 + (x2 - x1) * step / 12, y1 + (y2 - y1) * step / 12); time.sleep(0.12)
time.sleep(0.3)
q.cmd('input-send-event', events=[{'type': 'btn', 'data': {'down': False, 'button': button}}]); time.sleep(0.2)
alt(False)

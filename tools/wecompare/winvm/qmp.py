#!/usr/bin/env python3
# qmp.py <socket> <command> [args]  - talks to the Windows VM's QMP socket (winvm.sh)
#   shot <out.png>             screendump of the VM display
#   shots <out dir> <seconds>  screendumps as fast as QEMU makes them, <out dir>/<n>.png + times.txt
#   keys <key> [key...]        one press of each (QEMU qcode names, "ctrl-alt-delete" style combos with -)
#   type <text>                types ASCII text
#   pointer <x> <y> [w h]      moves an absolute pointer (usb-tablet) to pixel x, y of a w x h screen (default 1920x1080)
#   click [left|right]         one button press and release at the pointer
#   press | release [button]   one half of a click, to hold it
#   raw '<json>'               any QMP command, prints the reply
import json, os, socket, sys, time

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
        reply = self.read()
        if 'error' in reply:
            raise RuntimeError('%s: %s' % (name, reply['error']))
        return reply.get('return')

    def keys(self, combo, hold=80):
        self.cmd('send-key', keys=[{'type': 'qcode', 'data': k} for k in combo.split('-')], **{'hold-time': hold})

SHIFTED = {'!': '1', '@': '2', '#': '3', '$': '4', '%': '5', '^': '6', '&': '7', '*': '8', '(': '9', ')': '0',
           '_': 'minus', '+': 'equal', '{': 'bracket_left', '}': 'bracket_right', '|': 'backslash', ':': 'semicolon',
           '"': 'apostrophe', '<': 'comma', '>': 'dot', '?': 'slash', '~': 'grave_accent'}
PLAIN = {' ': 'spc', '-': 'minus', '=': 'equal', '[': 'bracket_left', ']': 'bracket_right', '\\': 'backslash',
         ';': 'semicolon', "'": 'apostrophe', ',': 'comma', '.': 'dot', '/': 'slash', '`': 'grave_accent',
         '\n': 'ret', '\t': 'tab'}

def qcode(c):
    if c.isalpha():
        return ('shift-' if c.isupper() else '') + c.lower()
    if c.isdigit():
        return c
    if c in PLAIN:
        return PLAIN[c]
    return 'shift-' + SHIFTED[c]

def main():
    q = QMP(sys.argv[1])
    op, args = sys.argv[2], sys.argv[3:]
    if op == 'shot':
        q.cmd('screendump', filename=os.path.abspath(args[0]), format='png')
    elif op == 'shots':
        out, secs = args[0], float(args[1])
        os.makedirs(out, exist_ok=True)
        times, t0, n = [], time.time(), 0
        while time.time() - t0 < secs:
            q.cmd('screendump', filename=os.path.abspath('%s/%05d.ppm' % (out, n)))
            times.append('%d %.4f\n' % (n, time.time() - t0))
            n += 1
        open(out + '/times.txt', 'w').write(''.join(times))
    elif op == 'keys':
        for k in args:
            q.keys(k)
            time.sleep(0.1)
    elif op == 'hold':
        # hold <key combo> <milliseconds>: the key stays down that long (movement keys of the editor's views)
        q.keys(args[0], hold=int(args[1]))
        time.sleep(int(args[1]) / 1000.0 + 0.3)
    elif op == 'type':
        for c in ' '.join(args):
            q.keys(qcode(c), hold=30)
            time.sleep(0.02)
    elif op == 'pointer':
        x, y = float(args[0]), float(args[1])
        w, h = (float(args[2]), float(args[3])) if len(args) > 3 else (1920.0, 1080.0)
        q.cmd('input-send-event', events=[
            {'type': 'abs', 'data': {'axis': 'x', 'value': round(x * 32767 / (w - 1))}},
            {'type': 'abs', 'data': {'axis': 'y', 'value': round(y * 32767 / (h - 1))}}])
    elif op == 'click':
        button = args[0] if args else 'left'
        for down in (True, False):
            q.cmd('input-send-event', events=[{'type': 'btn', 'data': {'down': down, 'button': button}}])
            time.sleep(0.08)
    elif op == 'press' or op == 'release':
        # press | release [left|right|middle]: only one half of a click
        q.cmd('input-send-event', events=[{'type': 'btn', 'data': {'down': op == 'press', 'button': args[0] if args else 'left'}}])
    elif op == 'drag':
        # drag <x1> <y1> <x2> <y2> [w h]: presses the left button at the first point, moves in steps and releases at the second
        x1, y1, x2, y2 = (float(a) for a in args[:4])
        w, h = (float(args[4]), float(args[5])) if len(args) > 5 else (1920.0, 1080.0)

        def place(x, y):
            q.cmd('input-send-event', events=[
                {'type': 'abs', 'data': {'axis': 'x', 'value': round(x * 32767 / (w - 1))}},
                {'type': 'abs', 'data': {'axis': 'y', 'value': round(y * 32767 / (h - 1))}}])

        place(x1, y1)
        time.sleep(0.3)
        q.cmd('input-send-event', events=[{'type': 'btn', 'data': {'down': True, 'button': 'left'}}])
        time.sleep(0.3)

        for step in range(1, 13):
            place(x1 + (x2 - x1) * step / 12, y1 + (y2 - y1) * step / 12)
            time.sleep(0.12)

        time.sleep(0.3)
        q.cmd('input-send-event', events=[{'type': 'btn', 'data': {'down': False, 'button': 'left'}}])
    elif op == 'wheel':
        # wheel <up|down> [count]: scrolls under the pointer
        button = 'wheel-up' if args[0] == 'up' else 'wheel-down'
        for _ in range(int(args[1]) if len(args) > 1 else 1):
            for down in (True, False):
                q.cmd('input-send-event', events=[{'type': 'btn', 'data': {'down': down, 'button': button}}])
            time.sleep(0.05)
    elif op == 'raw':
        msg = json.loads(args[0])
        print(json.dumps(q.cmd(msg['execute'], **msg.get('arguments', {}))))

main()

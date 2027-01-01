#!/usr/bin/env python3
"""Puppet IK frame by frame: several arms (two to four limbs, pole, ropes, angle limits) whose controllers follow a clip that a script
steps with setFrame, the bone matrices recorded the way bone_physics.py does it. Both engines' recordings compare directly.

    bone_ik.py make <outdir>
    bone_physics.py collect <outdir> <we.json> [--raw]      (next to a running render_we.py, SETTLE=8)
    bone_ik.py compare <we.json> <ours.json | scenestorage .bin>
"""
import json
import math
import struct
import sys

import bone_physics
from bone_physics import KEY

FRAMES = 37
IK = {"a": "1 0 0", "gd": "0 -1 0", "ge": False, "ik": True, "ikce": False, "ikcp": False, "ikcpn": 1, "ikfe": False, "ikg": True, "ikm": "",
      "ikr": True, "ikrd": 25, "ikrmax": 3.1415927, "ikrmin": 0, "ikse": True, "la": False, "lamax": "0 0 3.14", "lamin": "0 0 -3.14",
      "layout": "simple", "lt": False, "ltmax": 100, "m": 20, "preset": "custom", "presetresponsiveness": 67, "r": True, "rax": False,
      "ray": False, "raz": True, "re": False, "rf": 20, "ri": 30, "rs": 200, "s": 0, "se": False, "t": False, "tax": True, "tay": True,
      "taz": True, "tf": 20, "ti": 30, "tm": 200, "ts": 200}
ROPE = {"ikm": "rope", "ge": True, "ikr": False, "ikg": False, "m": 600, "tf": 5}
LIMIT = {"ik": False, "ikce": True, "ikrmin": 0.2, "ikrmax": 1.2}
# name: limbs, the end bone's settings, with a pole, settings of the second joint
ARMS = {
    'two limbs': (2, {}, False, None),
    'two limbs pole': (2, {}, True, None),
    'three limbs': (3, {}, False, None),
    'four limbs pole': (4, {}, True, None),
    'no stretch': (2, {"ikse": False}, False, None),
    'free end': (3, {"ikr": False}, False, None),
    'follows parent': (3, {"ikfe": True}, False, None),
    'limited': (3, {}, False, LIMIT),
    'soft': (2, {"ikrd": 80}, True, None),
    'rope': (4, ROPE, False, None),
    'rope no stretch': (4, {**ROPE, "ikse": False}, False, None),
}

SCRIPT = """'use strict';
const COUNT = %d, FRAMES = %d, rows = [];
let n = -1;
export function update(value) {
  n++;
  if (n > FRAMES) return value;
  const bones = [];
  for (let i = 0; i < COUNT; i++) { const m = thisLayer.getBoneTransform(i).m; bones.push([0, 1, 2, 4, 5, 6, 12, 13, 14].map(k => Number(m[k].toPrecision(5)))); }
  rows.push({ dt: engine.frametime, bones: bones });
  const clip = thisLayer.getAnimationLayer(0);
  clip.rate = 0;
  clip.setFrame(n < 4 ? 0 : Math.min((n - 4) * 0.7, 23));
  if (n === FRAMES) localStorage.set('%s', rows);
  return value;
}"""


def rig():
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1, 'priority': 0, 'id': 0}]
    controllers, subbases, tracks = [], [], []
    wave = lambda size, phase: {'c%d' % c: [{'frame': f, 'value': size * math.sin(f * 0.5 + phase + c)} for f in range(0, 25, 4)] for c in (0, 1)}
    for a, (name, (limbs, settings, pole, joint)) in enumerate(ARMS.items()):
        first = len(bones)
        x, y = (a % 4) * 60 - 90, (a // 4) * 40 - 40
        for k in range(limbs + 1):
            origin = (x, y) if k == 0 else (22, 8 if k % 2 else -8)
            bone = {'name': '%s %d' % (name, k), 'origin': '%g %g 0' % origin, 'angles': '0 0 0', 'parent': 0 if k == 0 else first + k - 1,
                    'priority': first + k, 'id': first + k}
            if k == limbs:
                bone['constraints'] = IK | {"ikd": limbs} | settings
            elif k == 1 and joint:
                bone['constraints'] = IK | joint
            bones.append(bone)
        end = first + limbs
        at = x + 22 * limbs, y + sum(8 if k % 2 else -8 for k in range(1, limbs + 1))
        controllers.append({'id': end, 'type': 0, 'origin': '%g %g 0' % at, 'angles': '0 0 0'})
        tracks.append({'id': end, 'type': 0, 'origin': wave(14, a), 'angles': {'c2': wave(0.6, a)['c0']}})
        if pole:
            controllers.append({'id': end, 'type': 1, 'origin': '%g %g 0' % (x + 20, y + 40), 'angles': '0 0 0'})
            tracks.append({'id': end, 'type': 1, 'origin': wave(25, a + 1)})
        subbases.append({'bone': first, 'chains': [{'endbone': end, 'joints': list(range(first, end + 1))}]})
    clip = {'id': 1, 'name': 'a', 'mode': 'loop', 'fps': 10, 'length': 24, 'bones': [], 'controllers': tracks}
    return bones, {'controllers': controllers, 'iksets': [{'bone': 0, 'subbases': subbases}]}, [clip]


def rows_of(path):
    data = open(path, 'rb').read()
    if not path.endswith('.bin'):
        return json.loads(data)['frames']
    at = data.index(__import__('hashlib').sha1(KEY.encode()).hexdigest().encode()) + 40
    return json.loads(data[at + 4:at + 4 + struct.unpack_from('<I', data, at)[0]][8:])


def both_rows(we, ours):
    a, b = rows_of(we), rows_of(ours)
    if not a or len(a) != len(b):
        sys.exit('the recordings do not fit together: %d rows from WE, %d from ours' % (len(a), len(b)))
    return a, b


def compare(we, ours):
    a, b = both_rows(we, ours)
    index = 1
    for name, (limbs, *_) in ARMS.items():
        worst = [0, 0]
        first = None
        for n, (p, q) in enumerate(zip(a, b)):
            for bone in range(index, index + limbs + 1):
                difference = [abs(u - v) for u, v in zip(p['bones'][bone], q['bones'][bone])]
                worst = [max(worst[0], *difference[:6]), max(worst[1], *difference[6:])]
                if first is None and (max(difference[:6]) > 0.005 or max(difference[6:]) > 0.1):
                    first = n, bone - index
        index += limbs + 1
        print('%-18s axes %.4f origin %.3f%s' % (name, *worst, '' if first is None else '  differs from frame %d at joint %d' % first))


if __name__ == '__main__':
    if sys.argv[1:2] == ['make']:
        bones, extra, clips = rig()
        bone_physics.make(sys.argv[2], bones, extra, clips, SCRIPT % (len(bones), FRAMES, KEY))
    elif sys.argv[1:2] == ['compare']:
        compare(*sys.argv[2:4])
    else:
        sys.exit(__doc__)

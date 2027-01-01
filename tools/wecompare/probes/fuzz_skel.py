#!/usr/bin/env python3
"""Random rigged FBX files (turned and scaled bones, sparse keys, blend shapes, cut and looped clips with root motion, attachments,
constraints, events) through the real resourcecompiler64.exe and through lwe-editor-tool skelmdl, compared byte for byte.

    fuzz_skel.py [first seed [end seed [work dir]]]

Needs what compile_skel.py needs; a differing seed keeps its files in <work dir>.
"""
import io
import json
import os
import random
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel as cs  # noqa: E402
import skel_fbx  # noqa: E402


def vector(r, low, high, digits=3):
    return tuple(round(r.uniform(low, high), digits) for _ in range(3))


def bones(r):
    out = []
    for i in range(r.randint(2, 7)):
        bone = {'name': 'b%d' % i, 'parent': None if i == 0 else r.randint(max(0, i - 3), i - 1), 't': vector(r, -2, 2)}
        if r.random() < 0.6:
            bone['r'] = vector(r, -170, 170, 2)
        if r.random() < 0.3:
            bone['s'] = vector(r, 0.4, 2) if r.random() < 0.5 else (r.choice([1.5, 2, 0.5]),) * 3
        if r.random() < 0.2:
            bone['pre'] = vector(r, -90, 90, 1)
        if r.random() < 0.1:
            bone['order'] = r.randint(0, 5)
        out.append(bone)
    return out


def stack(r, count):
    length = round(r.uniform(0.2, 2), 2)
    tracks = {}
    for bone in r.sample(range(count), r.randint(1, count)):
        curves = {}
        for channel, low, high in (('T', -2, 2), ('R', -200, 200), ('S', 0.5, 1.6)):
            if r.random() < 0.6:
                times = {round(r.uniform(0, length), 3) for _ in range(r.randint(0, 4))} | {0.0, length}
                curves[channel] = [(time,) + vector(r, low, high) for time in sorted(times)]
        if curves:
            tracks['b%d' % bone] = curves
    return tracks or {'b0': {'R': cs.spin(2, 40)}}


def editor(r, count, names):
    out = {}
    bone = lambda: 'b%d' % r.randrange(count)
    if r.random() < 0.7:
        out['clips'] = []
        for k in range(r.randint(1, 3)):
            cut = {'id': 50 + k, 'name': 'cut%d' % k, 'animation': r.choice(names + ['nope']), 'start': r.randint(-2, 20),
                   'end': r.randint(0, 50), 'matchloop': r.random() < 0.6}
            if r.random() < 0.4:
                cut.update(rootmotion=bone(), motionflags=r.choice([0x800, 0x1800, 0x8000, 0x3800, 0x7]))
            if r.random() < 0.3:
                cut['frameoffset'] = r.randint(0, 60)
            out['clips'].append(cut)
    if r.random() < 0.4:
        out['attachments'] = [{'name': 'at', 'bone': bone(), 'transform': ' '.join('%g' % r.uniform(-2, 2) for _ in range(16))}]
    if r.random() < 0.5:
        out['constraints'] = [{'bone': bone(), 'config': {'r': True, 're': True, 's': r.uniform(-5, 50), 'tm': r.uniform(-1, 20),
                                                          'a': '%g %g %g' % vector(r, -1, 1)}}]
    if r.random() < 0.5:
        out['events'] = [{'name': 'e%d' % k, 'frame': r.randint(-2, 30), 'animation': r.choice(names)} for k in range(4)]
    return out


def scene(seed):
    r = random.Random(seed)
    rig = bones(r)
    count = len(rig)
    stacks = {'clip%d' % k: stack(r, count) for k in range(r.randint(1, 3))}
    body = dict(name='body', parent=None, **skel_fbx.quad_strip(count, 1.0, 1.0, count))
    if r.random() < 0.35:
        points = range(len(body['positions']))
        body['shapes'] = [{'name': 's0', 'channel': 's0', 'deltas': {v: vector(r, -1, 1) for v in r.sample(points, r.randint(1, len(points)))}}]
        stacks['clip0']['s0'] = {'D': [(0, 0.0), (0.2, round(r.uniform(0, 100), 1))]}
    options = ', "separatedtrs": true' if r.random() < 0.4 else ''
    return {'bones': rig, 'meshes': [body], 'stacks': stacks, 'fps': r.choice([11, 6, 3]),
            'json': options + ', "editor": ' + json.dumps(editor(r, count, list(stacks)))}


def main():
    first = int(sys.argv[1]) if len(sys.argv) > 1 else 0
    end = int(sys.argv[2]) if len(sys.argv) > 2 else first + 100
    work = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else 'skel_fuzz')
    os.makedirs(work, exist_ok=True)

    def one(seed):
        said = io.StringIO()
        cs.run(work, 'k%d' % seed, scene(seed), said)
        return said.getvalue()

    bad = 0
    with ThreadPoolExecutor(3) as pool:
        for said in pool.map(one, range(first, end)):
            if 'identical' not in said and 'both refuse' not in said:
                bad += 1
                print(said, end='', flush=True)
    print('%d of %d match' % (end - first - bad, end - first))


if __name__ == '__main__':
    main()

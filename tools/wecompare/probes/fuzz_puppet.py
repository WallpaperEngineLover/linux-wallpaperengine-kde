#!/usr/bin/env python3
"""Random puppets (rigs, poses, constraints, controllers, clips, blend shapes, masks, channels, painted automatic meshes) through the real
resourcecompiler64.exe (we_compile.sh mdl) and through lwe-editor-tool: both files have to be byte identical.

    fuzz_puppet.py [first seed [end seed [work dir]]]

A differing seed keeps its source in <work dir>/models/s<seed>.json and both files in <work dir>/out.
"""
import json
import math
import os
import random
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_appearances as rig  # noqa: E402


def keys(r, length, low, high):
    out = []
    for frame in sorted(r.sample(range(-2, length + 3), min(r.randint(1, 5), length + 5))):
        key = {'frame': frame, 'value': round(r.uniform(low, high), r.choice([0, 2, 5]))}
        for side, sign in (('back', -1), ('front', 1)):
            if r.random() < 0.6:
                key[side] = {'enabled': r.random() < 0.7, 'x': round(sign * r.uniform(0, 2), 3), 'y': round(r.uniform(-8, 8), 3)}
        if r.random() < 0.2:
            key['step'] = r.random() < 0.8
        out.append(key)
    return out


def angles(r):
    return '%g %g %g' % (r.uniform(-1, 1), r.uniform(-1, 1), r.uniform(-3, 3)) if r.random() < 0.2 else '0 0 %g' % r.uniform(-3, 3)


def place(r):
    return '%g %g 0' % (r.uniform(-60, 60), r.uniform(-50, 50))


def constraints(r):
    out = {name: r.random() < 0.5 for name in ('r', 're', 'se', 'ge', 't', 'la') if r.random() < 0.8}
    for name, low, high in (('m', 0, 20), ('rs', 0, 200), ('rf', 0, 90), ('ri', 0, 100), ('s', -20, 200), ('tm', -3, 40), ('ltmax', 0, 99)):
        if r.random() < 0.7:
            out[name] = r.uniform(low, high) if r.random() < 0.7 else r.randint(low, high)
    if r.random() < 0.6:
        out['a'] = '%s %s %s' % (r.choice(['1', '0', '-1', '0.3']), r.choice(['1', '0', '0.7071']), r.choice(['0', '0', '1']))
    if r.random() < 0.6:
        out.update(lamin='0 0 %r' % r.uniform(-3.2, 0), lamax='0 0 %r' % r.uniform(0, 3.2), rax=r.random() < 0.5, ray=False, raz=True)
    if r.random() < 0.2:
        out['tipposition'] = '%g %g %g' % (r.uniform(-50, 50), r.uniform(-50, 50), r.choice([0, 3]))
    if r.random() < 0.3:
        out.update(ikce=True, ikrmin=r.uniform(-4, 1), ikrmax=r.uniform(-1, 4))
    if r.random() < 0.3:
        out.update(ikm=r.choice(['rope', 'fabrik']), ikfe=r.random() < 0.5, preset='hair')
    return out


def add_bones(r, puppet):
    bones = puppet['bones']
    for i in range(r.randint(0, 3)):
        bones.append({'id': 3 + i, 'name': 'x%d' % i, 'origin': place(r), 'angles': angles(r), 'parent': r.randint(0, 1 + i),
                      'priority': r.randint(0, 4)})
        if r.random() < 0.3:
            bones[-1]['priorityoffset'] = r.randint(-20, 20)
        if r.random() < 0.4:
            bones[-1]['blendrules'] = [{'target': str(r.choice([1, 2])), 'mode': r.choice(['origin', 'axis', '']), 'amin': 10, 'amax': 50}]
        if r.random() < 0.5:
            bones[-1]['constraints'] = constraints(r)
    base, count = len(bones), r.randint(2, 4)
    for i in range(count):
        bones.append({'id': 20 + i, 'name': 'k%d' % i, 'origin': place(r), 'angles': angles(r), 'parent': base + i - 1 if i else r.randint(0, base - 1)})
    puppet['controllers'] = [{'id': 20 + count - 1, 'type': kind, 'origin': place(r), 'angles': angles(r)} for kind in (0, 1) if r.random() < 0.6]
    if r.random() < 0.6:
        joints = list(range(base + 1, base + count - 1))
        puppet['iksets'] = [{'bone': 0, 'subbases': [{'bone': base, 'chains': [{'endbone': base + count - 1, 'joints': joints}]}]}]
        if r.random() < 0.4:
            bones[-1]['constraints'] = {'ikm': r.choice(['rope', 'fabrik']), 'ikfe': r.random() < 0.5, 'ikse': r.random() < 0.3}
    if r.random() < 0.5:
        puppet['referencepose'] = []
        for bone in r.sample(bones, r.randint(1, 3)):
            turn, wide, high = r.uniform(-2, 2), r.uniform(0.5, 1.5), r.uniform(0.5, 1.5)
            c, s = math.cos(turn), math.sin(turn)
            puppet['referencepose'].append({'id': bone['id'], 'alpha': round(r.uniform(0.3, 1), 2), 'transform': '%g %g 0 0 %g %g 0 0 0 0 1 0 %g %g 0 1' % (
                wide * c, wide * s, -high * s, high * c, r.uniform(-9, 9), r.uniform(-9, 9))})


def add_mesh(r, puppet, ids):
    vertices, faces = [], []
    rig.quad(rig.BODY, 1, 19, vertices, faces, r.randint(1, 3))
    rig.quad(rig.EYES[0], 2, 20, vertices, faces, r.randint(1, 2))
    for vertex in vertices:
        a, b = r.sample(ids, 2)
        weight = round(r.random(), 4)
        vertex.update(indices='%d %d 0 0' % (a, b), weights='%.4f %.4f 0 0' % (max(weight, 1 - weight), min(weight, 1 - weight)))
        if r.random() < 0.1:
            vertex['offset'] = '%g %g %g' % (r.uniform(-4, 4), r.uniform(-4, 4), r.choice([0, r.uniform(-4, 4)]))
    islands = [{'id': i, 'name': '', 'clippingmaskid': r.randint(0, 2), 'clippingmaskblendmode': r.choice(['additive', 'normal'])} for i in (19, 20)]
    puppet.update(vertices=vertices, faces=faces, vertexislands=islands)
    if r.random() < 0.4:
        puppet['facepriorities'] = [r.randint(-3, 3) for _ in faces]
    if r.random() < 0.4:
        puppet['clippingmasks'] = [{'id': k + 1, 'texture': name, 'invert': r.random() < 0.5, 'hidemaskgeometry': r.random() < 0.5}
                                   for k, name in enumerate(('mask', 'bodymask'))]
    if r.random() < 0.6:
        puppet['blendshapes'] = [{'id': i + 1, 'name': 's%d' % i, 'scriptaccess': r.random() < 0.4, 'vertices': [
            {'id': v, 'offset': '%g %g 0' % (r.uniform(-9, 9), r.uniform(-9, 9)), 'alpha': round(r.random(), 3)}
            for v in r.sample(range(1, len(vertices) + 1), 4)]} for i in range(r.randint(1, 3))]
        low, high = r.randint(-2, 0), r.randint(1, 3)
        puppet['expressions'] = [{'id': 9, 'name': 'e', 'dimensions': 1, 'xmin': low, 'xmax': high, 'blendshapematrix': [
            {'x': x, 'y': 0, 'blendshapes': {str(r.randint(1, 3)): round(r.random(), 3)}} for x in range(low, high + 1)]}]


def add_painted(r, puppet, ids):
    puppet.update(subdivision=r.randint(0, 3), padding=r.randint(0, 12), holes=r.random() < 0.5)
    puppet['weights'] = []
    for _ in range(r.randint(0, 40)):
        weight = round(r.random(), 5)
        puppet['weights'].append({'indices': '%d %d 0 0' % tuple(r.sample(ids, 2)), 'weights': '%.5f %.5f 0 0' % (weight, 1 - weight),
                                  'localpos': '%g %g 0' % (r.uniform(-120, 100), r.uniform(-60, 60))})
    if r.random() < 0.3:
        scale = round(r.uniform(0.2, 2), 2)
        puppet.update(extrusion=True, extrusionscale=scale, extrusionsmoothing=5, depth={'extrusionscale': scale, 'values': [
            '%g %g %g' % (r.uniform(-120, 100), r.uniform(-60, 60), r.uniform(-5, 20)) for _ in range(r.randint(3, 20))]})


def clip(r, ident, puppet, ids):
    length = r.randint(1, 14)
    out = {'id': ident, 'name': 'c%d' % ident, 'mode': r.choice(['loop', 'mirror', 'single']), 'wraploop': r.random() < 0.6,
           'fps': r.choice([10, 24, 30, 12.5]), 'length': length, 'bones': []}
    if r.random() < 0.4:
        out.update(smoothing=round(r.random(), 3), stiffness=round(r.uniform(0, 5), 3))
    for bone in r.sample(ids + [77], r.randint(0, len(ids))):
        track = {'id': bone}
        for channel, components, span in (('origin', ('c0', 'c1', 'c2'), 20), ('angles', ('c2',), 3), ('scale', ('c0', 'c1'), 2)):
            if r.random() < 0.5:
                track[channel] = {c: keys(r, length, -span, span) for c in components if r.random() < 0.7}
        if r.random() < 0.3:
            track['alpha'] = keys(r, length, 0, 1)
        if r.random() < 0.3:
            track['priorityoffset'] = keys(r, length, -200, 200)
        if r.random() < 0.15:
            track['enabled'] = False
        out['bones'].append(track)
    if r.random() < 0.6:
        out['expressionchannels'] = [{'id': 9, 'animation': keys(r, length, -2, 3)}]
    if r.random() < 0.6:
        out['controllers'] = [{'id': c['id'], 'type': c['type'], 'origin': {'c0': keys(r, length, -20, 20)}, 'angles': {'c2': keys(r, length, -1, 1)}}
                              for c in puppet['controllers']]
    out['blendrules'] = [{'id': b['id'], 'target': int(b['blendrules'][0]['target']), 'animation': keys(r, length, 0, 1)}
                         for b in puppet['bones'] if 'blendrules' in b]
    out['texturechannels'] = [{'id': 30 + r.randint(0, 4), 'animation': keys(r, length, 0, 1)}]
    out['events'] = [{'frame': r.choice([r.randint(0, length), r.uniform(0, length)]), 'name': 'e%d' % k} for k in range(r.randint(0, 4))]
    return out


def source(seed):
    r = random.Random(seed)
    document = rig.source({})
    puppet = document['puppet']
    add_bones(r, puppet)
    ids = [bone['id'] for bone in puppet['bones']]
    (add_mesh if r.random() < 0.7 else add_painted)(r, puppet, ids)
    if r.random() < 0.3:
        puppet['virtualshadowgeometry'] = True
    if r.random() < 0.3:
        puppet['weightislandhints'] = [{'boneid': r.choice(ids), 'position': '%g %g' % (r.uniform(-120, 100), r.uniform(-50, 50))}]
    if r.random() < 0.4:
        document['texturechannels'] = {'material': 'sheet_channelmap', 'channels': [{'id': 30 + k, 'elements': [dict(
            {name: round(r.uniform(0, 90), 2) for name in ('posx0', 'posy0', 'posx1', 'posy1')},
            **{name: round(r.random(), 3) for name in ('uvx0', 'uvy0', 'uvx1', 'uvy1')}, flipped=r.random() < 0.5)]} for k in range(r.randint(1, 5))]}
    document['animations'] = [clip(r, i + 1, puppet, ids) for i in range(r.randint(0, 3))]
    return document


def main():
    first = int(sys.argv[1]) if len(sys.argv) > 1 else 0
    end = int(sys.argv[2]) if len(sys.argv) > 2 else first + 200
    work = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else 'puppet_fuzz')
    os.environ['APP_RECOMPILE'] = '1'
    png = rig.prepare(work)
    names = ['s%d' % seed for seed in range(first, end)]
    rig.CASES = {name: lambda seed=int(name[1:]): source(seed) for name in names}
    rig.REFUSED = set()
    bad = 0
    with ThreadPoolExecutor(3) as pool:
        for name, same, text in pool.map(lambda name: rig.run(work, png, name), names):
            if same:
                for left in ('models/%s.json', 'out/%s.mdl', 'out/%s.mine.mdl'):
                    os.unlink(os.path.join(work, left % name))
            else:
                bad += 1
                print('%-8s %s' % (name, text), flush=True)
    print('%d of %d match' % (len(names) - bad, len(names)))


if __name__ == '__main__':
    main()

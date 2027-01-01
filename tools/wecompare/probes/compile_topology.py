#!/usr/bin/env python3
"""Puppets with a hand edited mesh (Editor/PuppetMesh), blend shapes, expressions and clips (Editor/PuppetMotion): the source the editor
writes goes through the real resourcecompiler64.exe and through lwe-editor-tool, both files have to be byte identical.

    compile_topology.py [work dir [case name...]]            random<N>: marked edges, moved points and weights of seed N
    compile_topology.py --scene <work dir> <out dir>     three of the compiled puppets in a scene, to render in WE and ours
"""
import json
import os
import random
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compile_appearances as base  # noqa: E402


def track(*keys):
    return [list(k) for k in keys]


def shape(ident, points, **more):
    return dict({'id': ident, 'name': 'shape%d' % ident, 'points': {str(p): v for p, v in points.items()}}, **more)


SHAPES = [shape(1, {p: [14, 10, 1] for p in range(1, 12)}), shape(2, {p: [-9, 4, 0.4] for p in range(8, 30)})]
MIX = [{'id': 3, 'name': 'mood', 'min': 0, 'max': 2, 'cells': {'0': {'1': 1}, '1': {'2': 0.8}, '2': {'1': 0.5, '2': 1}}}]


def clip(joints=None, expressions=None, length=20, **more):
    return dict({'name': 'talk', 'mode': 'loop', 'fps': 30, 'length': length, 'wraploop': True, 'joints': joints or {},
                 'expressions': expressions or {}}, **more)


TURN = {'2': [[], [], track((0, 0), (10, 25), (20, 0))]}
HELD = {'2': [track((0, 6)), track((0, -8)), track((0, 20)), track((0, 1.3)), track((0, 0.8)), []]}
CASES = {
    'locked': ([], None, []),
    'inner': ([], None, ['inner']),
    'reduce': ([], None, ['reduce'] * 5),
    'open': ([], None, ['open']),
    'shapes': ([], {'shapes': [dict(s, scriptaccess=True) for s in SHAPES]}, []),
    'fade': ([], {'shapes': [dict(SHAPES[0], scriptaccess=True, joint=2, fadestart=60, fadeend=5)]}, ['reduce']),
    'clip': ([], {'clips': [clip(TURN)]}, ['reduce']),
    'all': ([], {'shapes': SHAPES, 'expressions': MIX, 'clips': [clip(TURN, {'3': track((0, 0), (10, 2), (20, 0))}), clip(HELD)]}, ['reduce']),
    'uv': ([base.group()], None, ['reduce']),
    'mesh': ([base.group('mesh')], None, []),
    'mesh_all': ([base.group('mesh')], {'shapes': SHAPES, 'expressions': MIX, 'clips': [clip(TURN, {'3': track((0, 1))})]}, ['inner']),
    'scene_shape': ([], {'shapes': SHAPES, 'expressions': MIX, 'clips': [clip(None, {'3': track((0, 0))})]}, []),
    'scene_mix': ([], {'shapes': SHAPES, 'expressions': MIX, 'clips': [clip(None, {'3': track((0, 1.5))})]}, ['reduce']),
    'scene_pose': ([], {'shapes': SHAPES, 'expressions': MIX, 'clips': [clip(HELD, {'3': track((0, 0.5))})]}, ['inner']),
}
# marked edges of the locked mesh, as the 2.9 editor stores them: chain lengths and where the chains start
SPLICED = {
    'splice_one': [(1, 'inner')], 'splice_two': [(2, 'inner')], 'splice_long': [(6, 'inner')], 'splice_border': [(5, 'border')],
    'splice_first': [(5, 'first')], 'splice_fork': [(3, 'inner'), (3, 'same'), (3, 'same')],
    'splice_star': [(1, 'inner'), (1, 'same'), (1, 'same'), (1, 'same')], 'splice_many': [(4, 'inner'), (4, 'last'), (3, 'first')],
}
CASES.update({name: ([], None, []) for name in SPLICED})
CASES['splice_shapes'] = ([], {'shapes': SHAPES}, [])
SPLICED['splice_shapes'] = [(6, 'inner')]


def spliced(path, chains):
    document = json.load(open(path))
    puppet = document['puppet']
    vertices, faces = puppet['vertices'], puppet['faces']
    count = {}
    for face in faces:
        for k in range(3):
            edge = tuple(sorted((face[k], face[(k + 1) % 3])))
            count[edge] = count.get(edge, 0) + 1
    border = {v for edge, n in count.items() if n == 1 for v in edge}
    near = {v: sorted({w for e in count if v in e for w in e if w != v}) for v in range(len(vertices))}
    inner = [v for v in range(len(vertices)) if v not in border and near[v]]
    marked, start = [], None
    for length, where in chains:
        if where != 'same':
            start = {'inner': inner[len(inner) // 2], 'last': inner[-1], 'border': min(border), 'first': min(near)}[where]
        at = start
        for _ in range(length):
            ways = [w for w in near[at] if tuple(sorted((at, w))) not in marked and count[tuple(sorted((at, w)))] == 2]
            if not ways:
                break
            step = ways[len(ways) // 2]
            marked.append(tuple(sorted((at, step))))
            at = step
    beside = {}
    for a, b in marked:
        beside.setdefault(a, []).append(b)
        beside.setdefault(b, []).append(a)
    unique = puppet['vertexuniqueid']
    puppet['duplicatedvertices'] = {}
    for v, ends in beside.items():
        if len(ends) > 1:
            twins = list(range(unique + 1, unique + len(ends)))
            unique += len(twins)
            puppet['duplicatedvertices'][str(vertices[v]['id'])] = twins
            vertices[v]['duplicatedvertices'] = twins
            vertices[v]['adjacentvertexids'] = [vertices[w]['id'] for w in ends]
    puppet['vertexuniqueid'] = unique
    puppet['spliceedges'] = list(range(1, len(marked) + 1))
    puppet['incompletevertices'] = puppet['incompletefaces'] = []
    json.dump(document, open(path, 'w'))


def random_marks(path, seed):
    r = random.Random(seed)
    chains = [(r.randint(1, 8), r.choice(['inner', 'last', 'border', 'first']))]
    chains += [(r.randint(1, 6), r.choice(['inner', 'last', 'border', 'first', 'same', 'same'])) for _ in range(r.randint(0, 3))]
    spliced(path, chains)
    document = json.load(open(path))
    puppet = document['puppet']
    vertices = puppet['vertices']
    for vertex in vertices:
        r.shuffle(vertex.get('adjacentvertexids', []))
        if r.random() < 0.2:
            vertex['offset'] = '%g %g %g' % (round(r.uniform(-5, 5), 3), round(r.uniform(-5, 5), 3), r.choice([0, 0, 2.5]))
        if r.random() < 0.5:
            share = round(r.random(), 3)
            vertex.update(indices='1 2 0 0', weights='%g %g 0 0' % (share, 1 - share))
    if r.random() < 0.4:
        ids = [v['id'] for v in vertices] + [twin for v in vertices for twin in v.get('duplicatedvertices', [])]
        puppet['blendshapes'] = [{'id': 1, 'name': 'b', 'vertices': [{'id': i, 'offset': '%g %g 0' % (r.randint(-5, 5), r.randint(-5, 5)),
                                                                      'alpha': 1} for i in r.sample(ids, min(9, len(ids)))]}]
    if r.random() < 0.3:
        puppet['facepriorities'] = [r.randint(-2, 2) for _ in puppet['faces']]
    if r.random() < 0.3:
        puppet['virtualshadowgeometry'] = True
    json.dump(document, open(path, 'w'))


def run(work, png, name):
    seed = int(name[6:]) if name.startswith('random') else None
    groups, motion, steps = CASES[name] if seed is None else ([], None, ['reduce'] * (seed % 5))
    plain, node, made = (os.path.join(work, 'edited', name + end) for end in ('.json', '.motion.json', '.made.json'))
    document = base.automatic(groups, weights=False)
    document['puppet']['subdivision'] = 2
    if not groups:
        del document['puppet']['appearancegroups']
    json.dump(document, open(plain, 'w'))
    if motion:
        json.dump(motion, open(node, 'w'))
    subprocess.run([base.TOOL, 'weights', plain, png, made, 'topology', node if motion else '-', *steps], check=True)
    if name in SPLICED:
        spliced(made, SPLICED[name])
    if seed is not None:
        random_marks(made, seed)
    base.CASES[name] = lambda: json.load(open(made))
    return base.run(work, png, name)


def scene(work, out):
    for sub in ('models', 'materials'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    names = ('uv_default', 'scene_mesh', 'scene_uv_clip', 'scene_mesh_clip')
    chosen = ('scene_shape', 'scene_mix', 'scene_pose', 'scene_shape')
    staged = os.path.join(work, 'staged')
    shutil.rmtree(staged, ignore_errors=True)
    os.makedirs(os.path.join(staged, 'out'))
    shutil.copytree(os.path.join(work, 'materials'), os.path.join(staged, 'materials'))
    for name, own in zip(names, chosen):
        shutil.copy(os.path.join(work, 'out', own + '.mdl'), os.path.join(staged, 'out', name + '.mdl'))
    base.scene(staged, out)
    path = os.path.join(out, 'scene.json')
    document = json.load(open(path))
    layers = document['objects'][2]['animationlayers']
    for item in document['objects'][:2]:
        item['animationlayers'] = [dict(layers[0], id=200 + item['id'])]
    json.dump(document, open(path, 'w'))


def main():
    if sys.argv[1:2] == ['--scene']:
        return scene(sys.argv[2], sys.argv[3])
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'topology_work')
    png = base.prepare(work)
    os.makedirs(os.path.join(work, 'edited'), exist_ok=True)
    os.environ['APP_RECOMPILE'] = '1'
    names = [n for n in CASES if len(sys.argv) < 3 or n in sys.argv[2:]]
    names += [n for n in sys.argv[2:] if n.startswith('random')]
    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda name: run(work, png, name), names))
    for name, _, text in results:
        print('%-18s %s' % (name, text))
    print('%d of %d match' % (sum(ok for _, ok, _ in results), len(results)))


if __name__ == '__main__':
    main()

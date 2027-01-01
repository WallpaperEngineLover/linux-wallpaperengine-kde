#!/usr/bin/env python3
"""Broken and odd puppet sources: takes the sources of the other probes, changes a few places of the JSON (a key gone, a
value of another type, a list entry twice, two values swapped, an id that is not there) and compiles each with the real
resourcecompiler64.exe and lwe-editor-tool. Both have to write the same bytes or both nothing.

    mutate_json.py <family> [work dir [first seed [last seed]]]        family: appearances, graph, or the work dir of
                                                                       another probe with its models/*.json
    MUTATE=valid mutate_json.py ...    keeps the source valid: random bones, bone weights with ties, priorities, parents,
                                       vertex order and positions
    mutate_json.py <family> <work dir> <seed>                          one seed, prints what was changed
"""
import copy
import json
import os
import random
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool')
ODD = [None, 0, 1, -1, 2, 7, 0.5, 65536, 4294967296, '', '0', '1', 'x', '1 2 3', True, False, [], {}, [1], {'id': 1}]


def places(node, path=()):
    items = node.items() if isinstance(node, dict) else enumerate(node) if isinstance(node, list) else ()
    for key, value in items:
        yield path + (key,)
        yield from places(value, path + (key,))


def at(node, path):
    for key in path:
        node = node[key]
    return node


def mutate(document, rng, skip):
    document, done = copy.deepcopy(document), []
    for _ in range(rng.choice((1, 1, 1, 2, 3))):
        spots = [p for p in places(document) if not skip(p)]
        if not spots:
            break
        # the few keys of the head are as likely as the many vertices
        kinds = sorted({tuple(k for k in p if isinstance(k, str)) for p in spots})
        kind = rng.choice(kinds)
        path = rng.choice([p for p in spots if tuple(k for k in p if isinstance(k, str)) == kind])
        parent, key, action = at(document, path[:-1]), path[-1], rng.choice(('drop', 'odd', 'twice', 'swap', 'bump'))
        if action == 'drop':
            del parent[key]
        elif action == 'twice' and isinstance(parent, list):
            parent.insert(key, copy.deepcopy(parent[key]))
        elif action == 'swap':
            other = rng.choice([p for p in spots if p[-1] == key] or [path])
            try:
                parent[key] = copy.deepcopy(at(document, other))
            except (KeyError, IndexError, TypeError):
                continue
        elif action == 'bump' and isinstance(parent[key], (int, float)) and not isinstance(parent[key], bool):
            parent[key] += rng.choice((-1, 1, 1, 100))
        else:
            action = 'odd'
            parent[key] = copy.deepcopy(rng.choice(ODD))
        now = json.dumps(parent[key])[:40] if action in ('odd', 'bump', 'swap') else ''
        done.append(('%s %s %s' % (action, '.'.join(map(str, path)), now)).strip())
    return document, done


def weights(rng, bones):
    used = rng.sample(bones, min(len(bones), rng.choice((1, 2, 2, 3, 4))))
    parts = rng.choice({1: [(1,)], 2: [(.5, .5), (.75, .25), (.6, .4)], 3: [(.5, .25, .25), (.4, .4, .2)],
                        4: [(.25, .25, .25, .25), (.4, .3, .2, .1), (.5, .3, .1, .1)]}[len(used)])
    fill = lambda values: ' '.join('%g' % v for v in list(values) + [0] * (4 - len(values)))
    return fill(used), fill(parts)


def shuffled(document, rng, skip):
    document, done = copy.deepcopy(document), []
    puppet = document['puppet']
    for _ in range(rng.randrange(3)):
        index = len(puppet['bones'])
        numbered = {b['id'] for b in puppet['bones'] if 'id' in b}
        puppet['bones'].append({'id': max(numbered | {index - 1}) + 1, 'name': 'extra%d' % index, 'parent': rng.randrange(index),
                                'origin': '%d %d 0' % (rng.randrange(-30, 40), rng.randrange(-30, 40)), 'angles': rng.choice(('0 0 0', '0 0 0.5', '0 0 -1.2', '0 0 3', '0.3 0 0', '0 -0.7 0', '0.2 0.4 -2'))})
    places = [w for w in (puppet.get('vertices') or []) + (puppet.get('weights') or []) if 'weights' in w]
    share = rng.choice((.1, .5, 1))
    for vertex in places:
        if rng.random() < share:
            vertex['indices'], vertex['weights'] = weights(rng, [b.get('id', i) for i, b in enumerate(puppet['bones'])])
    done.append('%d bones, weights %g' % (len(puppet['bones']), share))
    if rng.random() < .4:
        for bone in puppet['bones']:
            bone['priority'] = rng.randrange(-2, 3)
        done.append('priorities')
    if puppet.get('vertices') and rng.random() < .4:
        rng.shuffle(puppet['vertices'])
        done.append('vertex order')
    if puppet.get('facepriorities') and rng.random() < .4:
        puppet['facepriorities'] = [rng.randrange(-2, 3) for _ in puppet['facepriorities']]
        done.append('face priorities')
    if puppet.get('vertices') and rng.random() < .3:
        for vertex in rng.sample(puppet['vertices'], len(puppet['vertices']) // 4):
            x, y, z = map(float, vertex['position'].split())
            vertex['position'] = '%g %g %g' % (x + rng.randrange(-4, 5), y + rng.randrange(-4, 5), z)
        done.append('positions')
    return document, done


if os.environ.get('MUTATE') == 'valid':
    mutate = shuffled


def outputs(kind, source, options, root, env):
    real, mine = root + '/out/a.mdl', root + '/out/a.mine.mdl'
    for path in (real, mine):
        if os.path.exists(path):
            os.unlink(path)
    we = subprocess.run([COMPILE, 'mdl', source, real], capture_output=True, text=True, env=env)
    ours = subprocess.run([TOOL, kind, source, mine, *options], capture_output=True, text=True)
    read = lambda p: open(p, 'rb').read() if os.path.exists(p) else None
    return read(real), read(mine), we, ours


def appearances(work):
    import compile_appearances as ca
    png = ca.prepare(work)
    names = sorted(n for n in ca.CASES if n not in ca.REFUSED)

    def one(rng, seed):
        name = rng.choice(names)
        document, done = mutate(ca.CASES[name](), rng, lambda p: p[-1] in ('texture', 'material', 'version') or p[-1] == 'puppet')
        source = '%s/models/m%d.json' % (work, seed)
        json.dump(document, open(source, 'w'))
        return name, done, source, 'mdl', [png]
    return one


def graph(work):
    import compile_skel as cs
    import graph_compile as gc
    import skel_fbx
    names = sorted(gc.CASES)

    def one(rng, seed):
        name = rng.choice(names)
        block, done = mutate(gc.CASES[name], rng, lambda p: False)
        case = 'm%d' % seed
        folder = '%s/models/%s' % (work, case)
        os.makedirs(folder, exist_ok=True)
        source = '%s/%s.fbx' % (folder, case)
        open(source, 'wb').write(skel_fbx.build(gc.scene(block), binary=True))
        json.dump({'normals': True, 'tangentspace': True, 'skinning': True, 'editor': block}, open('%s/%s.json' % (folder, case), 'w'))
        return name, done, source, 'skelmdl', ['materials/models/' + case]
    return one


def files(folder, work):
    import glob
    names = sorted(glob.glob(folder + '/models/*.json'))
    names = [p for p in names if 'puppet' in json.load(open(p))]
    for path in glob.glob(folder + '/materials/**/*', recursive=True):
        target = work + path[len(folder):]
        os.makedirs(os.path.dirname(target), exist_ok=True)
        if os.path.isfile(path):
            shutil.copy(path, target)
    pictures = [p for p in (glob.glob(folder + '/materials/*.png') + glob.glob(folder + '/*.png')) if 'mask' not in p]

    def one(rng, seed):
        path = rng.choice(names)
        document, done = mutate(json.load(open(path)), rng, lambda p: p[-1] in ('texture', 'material', 'version', 'puppet'))
        source = '%s/models/m%d.json' % (work, seed)
        json.dump(document, open(source, 'w'))
        texture = str(document['puppet'].get('texture', '')).split('/')[-1] if isinstance(document.get('puppet'), dict) else ''
        own = [p for p in pictures if os.path.basename(p) == texture + '.png']
        return os.path.basename(path)[:-5], done, source, 'mdl', (own or pictures)[:1]
    return one


FAMILIES = {'appearances': appearances, 'graph': graph}


def main():
    family = sys.argv[1]
    work = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else 'mutate_%s_work' % os.path.basename(family.rstrip('/')))
    seeds = [int(v) for v in sys.argv[3:5]] or [0, 100]
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
    make = FAMILIES[family](work) if family in FAMILIES else files(os.path.abspath(family), work)
    env = dict(os.environ, WE_COMPILE_CWD_ROOT='1', WE_WINEDEBUG='+debugstr', WE_COMPILE_TIMEOUT='15')

    def one(seed):
        rng = random.Random('%s%d' % (os.path.basename(family.rstrip('/')), seed))
        name, done, source, kind, options = make(rng, seed)
        # its own project: the wrapper copies the whole of it for every run
        root = '%s/s%d' % (work, seed)
        target = root + source[len(work):]
        os.makedirs(os.path.dirname(target), exist_ok=True)
        os.makedirs(root + '/out', exist_ok=True)
        for path in {source, os.path.splitext(source)[0] + '.json'}:
            os.replace(path, os.path.splitext(target)[0] + os.path.splitext(path)[1])
        if not os.path.exists(root + '/materials'):
            os.symlink(work + '/materials', root + '/materials')
        a, b, we, ours = outputs(kind, target, options, root, env)
        said = [line.split('OutputDebugStringA ', 1)[1].strip('"').replace('\\n', '') for line in (we.stdout + we.stderr).splitlines() if 'OutputDebugStringA ' in line]
        text = 'seed %d %s: %s | WE %s | ours %s' % (seed, name, '; '.join(done), 'writes %d' % len(a) if a else 'nothing %s' % (said[-1:] or ''),
                                                     'writes %d' % len(b) if b else 'nothing %s' % ours.stderr.strip()[-110:])
        return a == b and ours.returncode in (0, 1), text + (' (ended with %d)' % ours.returncode if ours.returncode not in (0, 1) else ''), a is None

    results = []
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        for same, text, refused in pool.map(one, range(seeds[0], seeds[1]) if len(seeds) > 1 else seeds):
            results.append((same, text, refused))
            if not same or len(seeds) == 1:
                print(text, flush=True)
    print('%d of %d agree (%d refused by both)' % (sum(r[0] for r in results), len(results), sum(r[0] and r[2] for r in results)))


if __name__ == '__main__':
    main()

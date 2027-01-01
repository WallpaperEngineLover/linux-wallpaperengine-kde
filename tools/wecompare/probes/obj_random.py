#!/usr/bin/env python3
"""obj_random.py [work dir] [first seed] [count]: random Wavefront files through the real resourcecompiler64.exe -mdl and `lwe-editor-tool obj`,
byte for byte (compile_fbx.compare). Seeds from 1000 on add vertex colours, third texture coordinates, line continuations, indented lines,
CR LF and files without a library. Polygons of 3 to 7 corners (concave and folded ones too), relative indices, faces without
normals or texture coordinates next to faces with them, several objects, groups, smoothing groups and materials, repeated
vertices, faces without area, line elements, materials with one picture. Options as the editor writes them.
"""
import json
import os
import random
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_fbx  # noqa: E402

MTL = ('newmtl red\nKd 0.8 0.2 0.2\nnewmtl blue\nKd 0.2 0.2 0.8\nnewmtl green\nKd 0.1 0.9 0.1\nmap_Kd leaf.png\n'
       'newmtl lime\nKd 0.5 0.9 0.1\nmap_Kd leaf.png\n')


def make(seed):
    rng = random.Random(seed)
    digits = rng.choice([1, 2, 6])
    number = lambda low, high: '%.*g' % (digits + 1, rng.uniform(low, high))
    out = ['mtllib case.mtl']
    counts = [0, 0, 0]
    with_uv, with_normal = rng.random() < 0.85, rng.random() < 0.7
    odd = rng.random() < 0.3
    for part in range(rng.randint(1, 3)):
        out.append('%s part%d' % (rng.choice('og'), part))
        first = counts[0]
        flat = rng.random() < 0.3
        for _ in range(rng.randint(4, 14)):
            repeat = [l for l in out if l.startswith('v ')]
            if repeat and rng.random() < 0.15:
                out.append(rng.choice(repeat))
            else:
                out.append('v %s %s %s' % (number(-3, 3), number(-3, 3), '0' if flat else number(-3, 3)))
            counts[0] += 1
        if with_uv:
            for _ in range(rng.randint(1, 8)):
                out.append('vt %s %s' % (number(-0.5, 1.5), number(-0.5, 1.5)))
                counts[1] += 1
        if with_normal:
            for _ in range(rng.randint(1, 6)):
                out.append('vn %s %s %s' % (number(-1, 1), number(-1, 1), number(-1, 1)))
                counts[2] += 1
        for _ in range(rng.randint(1, 10)):
            if rng.random() < 0.3:
                out.append('usemtl ' + rng.choice(['red', 'blue', 'green', 'lime', 'nowhere']))
            if rng.random() < 0.15:
                out.append('s ' + rng.choice(['1', '2', 'off']))
            if odd and rng.random() < 0.15:
                out.append('l %d %d' % (first + 1, first + 2))
            size = rng.choice([3, 3, 3, 4, 4, 5, 6, 7])
            corners = rng.sample(range(first, counts[0]), min(size, counts[0] - first))
            if odd and rng.random() < 0.15:
                corners[-1] = corners[0]
            relative = rng.random() < 0.2
            uv, normal = with_uv and not (odd and rng.random() < 0.2), with_normal and not (odd and rng.random() < 0.2)

            def index(value, total):
                return str(value - total if relative else value + 1)

            row = []
            for corner in corners:
                text = index(corner, counts[0])
                if uv or normal:
                    text += '/' + (index(rng.randrange(counts[1]), counts[1]) if uv else '')
                if normal:
                    text += '/' + index(rng.randrange(counts[2]), counts[2])
                row.append(text)
            out.append('f ' + ' '.join(row))
    if seed >= 1000:
        out = oddities(rng, out)
    return ('\r\n' if seed >= 1000 and rng.random() < 0.3 else '\n').join(out + [''])


def oddities(rng, out):
    colours, third = rng.random() < 0.4, rng.random() < 0.4
    lines = []
    for line in out:
        if line.startswith('v ') and colours and rng.random() < 0.8:
            line += ' %.3g %.3g %.3g' % tuple(rng.random() for _ in range(3))
        if line.startswith('vt ') and third and rng.random() < 0.7:
            line += ' %.3g' % rng.random()
        if line.startswith('f ') and rng.random() < 0.1:
            at = line.rindex(' ')
            lines.append(line[:at] + ' \\')
            line = line[at + 1:]
        elif line.startswith(('f ', 'usemtl')) and rng.random() < 0.05:
            line = ' ' + line
        elif rng.random() < 0.03:
            lines += ['', '# note', 'g', 'o again', 'g part0']
        lines.append(line)
    if rng.random() < 0.15:
        lines.remove('mtllib case.mtl')
    return lines


def case(work, seed):
    tag = 'rnd%d' % seed
    folder = os.path.join(work, 'models', tag)
    os.makedirs(folder, exist_ok=True)
    source = os.path.join(folder, tag + '.obj')
    open(source, 'w').write(make(seed))
    open(os.path.join(folder, 'case.mtl'), 'w').write(MTL)
    return seed, compile_fbx.compare(work, tag, source, json.dumps({'normals': True, 'tangentspace': True, 'separatematerials': True}))


def main():
    work = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_objrnd'
    start = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 100
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        results = list(pool.map(lambda seed: case(work, seed), range(start, start + count)))
    print('different: %s' % [seed for seed, same in results if not same])
    print('%d of %d identical' % (sum(bool(same) for _, same in results), len(results)))


if __name__ == '__main__':
    main()

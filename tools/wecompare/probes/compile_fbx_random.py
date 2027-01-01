#!/usr/bin/env python3
"""compile_fbx_random.py [work dir] [first seed] [end seed]: small random FBX files through the real resourcecompiler64.exe -mdl and through
lwe-editor-tool, compared byte for byte. Every seed gives a still file (`obj`) and an animated one (`skelmdl`). They mix what exporters differ in:
layers by corner, by control point and with mappings Assimp drops, texture coordinate indices of -1, lines and points between the faces, mirrored
and turned nodes, materials of one name, missing material layers. Refused by both counts as equal. About 0.2 s a file.
"""
import os
import random
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import skel_fbx  # noqa: E402
from compile_skel import COMPILE, TOOL  # noqa: E402

MATERIALS = ['mat', 'mat.001', 'a b', 'x|y', 'mat', 'other']
PICTURES = ['a.png', 'b.png', 't/a.png', 'c d.jpg']
SLOTS = ['DiffuseColor', 'DiffuseColor', 'Maya|baseColor', 'NormalMap']


def child(node, name):
    return next((c for c in node.children if c.name == name), None)


def named(nodes, name):
    return [n for n in nodes if n.name == name]


def random_mesh(r, number, materials):
    def triple(low, high, digits):
        return tuple(round(r.uniform(low, high), digits) for _ in range(3))

    positions = [triple(-2, 2, 2) for _ in range(r.randint(3, 9))]
    if r.random() < .3:
        positions += positions[:3]
    sizes = [3, 3, 3, 4, 4, 5, 6, 2, 1] if r.random() < .5 else [3, 3, 4]
    polygons = [r.sample(range(len(positions)), min(r.choice(sizes), len(positions))) for _ in range(r.randint(1, 5))]
    corners = sum(map(len, polygons))
    mesh = {'name': 'm%d' % number, 'parent': 0 if r.random() < .3 else None, 'positions': positions, 'polygons': polygons,
            't': triple(-3, 3, 2) if r.random() < .5 else (0, 0, 0), 'r': triple(-90, 90, 1) if r.random() < .4 else (0, 0, 0),
            's': r.choice([(1, 1, 1), (1, 1, 1), (2, 1, 1), (-1, 1, 1)])}
    if r.random() < .8:
        normals = [triple(-1, 1, 2) for _ in range(3)]
        mesh['normals'] = [r.choice(normals) for _ in range(corners)]
    if r.random() < .8:
        mesh['uvs'] = [(round(r.random(), 2), round(r.random(), 2)) for _ in range(corners)]
    if r.random() < .5:
        mesh['materials'] = [r.randrange(len(materials)) for _ in polygons]
    if r.random() < .5:
        mesh['weights'] = {0: [(v, round(r.random(), 2)) for v in range(len(positions))]}
    if r.random() < .2:
        mesh['colors'] = [{'values': [tuple(round(r.random(), 2) for _ in range(4)) for _ in range(corners)]}]
    return mesh


def remap(r, layer, values, index, width, counts, kinds):
    """another mapping for a layer: the kind names the mapping, `+` means through an index"""
    points, corners, polygons = counts
    kind = r.choice(kinds)
    mapping = kind.rstrip('+')
    amount = {'ByVertice': points, 'ByVertex': points, 'ByPolygonVertex': corners, 'ByPolygon': polygons, 'AllSame': 1, 'short': max(1, corners - 2)}[mapping]
    layer.children = [c for c in layer.children if c.name != index]
    child(layer, 'MappingInformationType').props = ['ByPolygonVertex' if mapping == 'short' else mapping]
    child(layer, 'ReferenceInformationType').props = ['IndexToDirect' if kind.endswith('+') else 'Direct']
    given = 4 if kind.endswith('+') else amount
    child(layer, values).props = [('d', [round(r.uniform(-1, 1), 2) for _ in range(given * width)])]
    if kind.endswith('+'):
        layer.children.append(skel_fbx.N(index, [('i', [r.randrange(4) for _ in range(amount)])]))
    return kind


def random_file(seed, animated):
    r = random.Random(seed * 2 + animated)
    materials = [r.choice(MATERIALS) for _ in range(r.randint(1, 3))]
    scene = {'bones': [{'name': 'a', 'parent': None, 't': (0, 0, 0)}, {'name': 'b', 'parent': 0, 't': (1, 0, 0)}],
             'materials': materials, 'meshes': [random_mesh(r, i, materials) for i in range(r.randint(1, 3))],
             'stacks': {'clip': {'a': {'T': [(0, 1, 0, 0), (1, 2, 0, 0)]}}} if animated else {}}
    tree = skel_fbx.build_tree(scene)
    objects = named(tree, 'Objects')[0]
    links = named(tree, 'Connections')[0]
    features = []
    for geometry, mesh in zip(named(objects.children, 'Geometry'), scene['meshes']):
        counts = len(mesh['positions']), sum(map(len, mesh['polygons'])), len(mesh['polygons'])
        normals, uvs, material = (child(geometry, 'LayerElement' + k) for k in ('Normal', 'UV', 'Material'))
        if normals and r.random() < .5:
            features.append('normals ' + remap(r, normals, 'Normals', 'NormalsIndex', 3, counts, [
                'ByVertice', 'ByVertice+', 'ByVertex', 'ByPolygonVertex+', 'ByPolygon', 'AllSame', 'short']))
        if uvs and r.random() < .5:
            if r.random() < .25:
                child(uvs, 'UVIndex').props[0][1][0] = -1
                features.append('uv index -1')
            else:
                features.append('uvs ' + remap(r, uvs, 'UV', 'UVIndex', 2, counts, ['ByVertice', 'ByVertice+', 'ByPolygonVertex']))
        if material and r.random() < .1:
            geometry.children.remove(material)
            features.append('no material layer')
    for number, material in enumerate(named(objects.children, 'Material')):
        if r.random() < .4:
            texture = 9000 + number
            objects.children.append(skel_fbx.obj('Texture', texture, 't', '', [skel_fbx.N('RelativeFilename', [r.choice(PICTURES)])]))
            links.children.append(skel_fbx.connect('OP', texture, material.props[0][1], r.choice(SLOTS)))
    data = b'Kaydara FBX Binary  \x00\x1a\x00' + struct.pack('<I', 7400)
    for node in tree:
        data += skel_fbx.binary_node(node, len(data))
    return data + b'\0' * 13, features


def compare(work, seed, animated):
    name = 's%d%s' % (seed, 'a' if animated else 's')
    data, features = random_file(seed, animated)
    folder = os.path.join(work, 'models', name)
    os.makedirs(folder, exist_ok=True)
    fbx = os.path.join(folder, name + '.fbx')
    open(fbx, 'wb').write(data)
    open(os.path.join(folder, name + '.json'), 'w').write('{"normals": true, "tangentspace": true, "skinning": true}')
    real, mine = (os.path.join(work, name + end) for end in ('.real.mdl', '.mine.mdl'))
    for path in (real, mine):
        if os.path.exists(path):
            os.unlink(path)
    subprocess.run([COMPILE, 'mdl', fbx, real], capture_output=True)
    ours = subprocess.run([TOOL, 'skelmdl' if animated else 'obj', fbx, mine, 'materials/models/' + name], capture_output=True, text=True)
    a, b = (open(path, 'rb').read() if os.path.exists(path) else None for path in (real, mine))
    if a == b and (a or ours.returncode == 1):
        return True
    print('%-7s DIFFERS (real %s, ours %s bytes, ended with %d) %s' % (name, a and len(a), b and len(b), ours.returncode, ', '.join(features)))
    return False


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_fbx_random')
    first, end = int(sys.argv[2]) if len(sys.argv) > 2 else 0, int(sys.argv[3]) if len(sys.argv) > 3 else 100
    jobs = [(work, seed, animated) for seed in range(first, end) for animated in (0, 1)]
    with ThreadPoolExecutor(3) as pool:
        results = list(pool.map(lambda job: compare(*job), jobs))
    print('%d of %d identical' % (sum(results), len(results)))
    sys.exit(0 if all(results) else 1)


if __name__ == '__main__':
    main()

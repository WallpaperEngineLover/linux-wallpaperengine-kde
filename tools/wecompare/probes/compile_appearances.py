#!/usr/bin/env python3
"""Puppet appearances (`puppet.appearancegroups`, WE 2.9: drawings a part can switch between) through the real
resourcecompiler64.exe (we_compile.sh mdl) and through lwe-editor-tool: both files have to be byte identical.

    compile_appearances.py [work dir [case name...]]
    compile_appearances.py --scene <work dir> <out dir>     a scene with four of the compiled puppets, to render in WE and ours
    compile_appearances.py --fixtures <work dir> <case name>...     the unit test's AppearanceFixtures.h (real compiler's hashes)

The sheet: a body on the left, three eyes of different sizes next to it (the first is the reference). APP_RECOMPILE=1
runs the real compiler again for cases it already did.
"""
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool')
W, H = 256, 128
BODY = (10, 10, 80, 100)
EYES = [(120, 20, 30, 20), (160, 22, 34, 20), (205, 30, 30, 26)]


def shape(box):
    x, y, w, h = box
    return {'anchors': [[x, y], [x + w // 2, y + h // 2]], 'bounds': {'x': x, 'y': y, 'width': w, 'height': h}}


def quad(box, bone, island, vertices, faces, grid=1, weights=None):
    x, y, w, h = box
    base = len(vertices)
    for j in range(grid + 1):
        for i in range(grid + 1):
            px, py = x + w * i / grid, y + h * j / grid
            vertices.append({'id': len(vertices) + 1, 'position': '%g %g 0' % (px - W / 2, H / 2 - py), 'offset': '0 0 0',
                             'uvs': '%g %g' % (px / W, py / H), 'indices': '%d 0 0 0' % bone, 'weights': weights or '1 0 0 0',
                             'vertexisland': island})
    for j in range(grid):
        for i in range(grid):
            a = base + j * (grid + 1) + i
            faces += [[a, a + grid + 1, a + 1], [a + 1, a + grid + 1, a + grid + 2]]


def bones():
    return [{'id': 1, 'name': 'root', 'origin': '-78 4 0', 'angles': '0 0 0', 'parent': -1, 'priority': 0},
            {'id': 2, 'name': 'eye', 'origin': '7 34 0', 'angles': '0 0 0', 'parent': 0, 'priority': 1}]


def group(kind='uv', default=11, order=(0, 1, 2), offsets=None, name='eyes'):
    entries = []
    for k in order:
        dx, dy = (offsets or {}).get(k, (EYES[k][0] - EYES[0][0], EYES[k][1] - EYES[0][1]))
        entries.append({'id': 11 + k, 'name': 'eye%d' % k, 'offset': '%g %g' % (dx, dy), 'shapes': [shape(EYES[k])]})
        if kind == 'mesh':
            entries[-1]['vertexislands'] = [20 + k]
    return {'id': 5, 'name': name, 'type': kind, 'reference': 11, 'default': default, 'origin': '120 20',
            'vertexislands': [20] if kind == 'uv' else [], 'sourceislands': [21, 22] if kind == 'uv' else [], 'appearances': entries}


def source(puppet, clips=None, **more):
    document = {'version': 'PUED0003', 'skinning': True, 'editor': {'width': W, 'height': H},
                'puppet': dict(texture='materials/sheet', material='sheet', bones=bones(), **puppet)}
    if clips is not None:
        document['animations'] = clips
    document.update(more)
    return document


def locked(groups, clips=None, grid=1, eyes=(0, 1, 2), weights=None, **puppet):
    vertices, faces = [], []
    quad(BODY, 1, 19, vertices, faces, 2)
    for k in eyes:
        quad(EYES[k], 2, 20 + k, vertices, faces, grid, weights)
    islands = [{'id': i, 'name': '', 'clippingmaskid': 0} for i in (19, 20, 21, 22)]
    return source(dict(vertices=vertices, faces=faces, vertexislands=islands, appearancegroups=groups, **puppet), clips)


def samples(points, named=None):
    out = []
    for x, y, bone in points:
        out.append({'indices': '%d 0 0 0' % bone, 'weights': '1 0 0 0', 'localpos': '%g %g 0' % (x - W / 2, H / 2 - y)})
        if named and bone == 2:
            out[-1].update(named)
    return out


def automatic(groups, weights=True, clips=None, **puppet):
    entries = dict(appearancegroups=groups, subdivision=0, padding=4, **puppet)
    if weights:
        entries['weights'] = weights if isinstance(weights, list) else samples([(50, 60, 1), (135, 30, 2), (177, 32, 2), (220, 43, 2)])
    return source(entries, clips)


def clip(keys, length=4, mode='loop', wrap=False, group_id=5, ident=1):
    return {'id': ident, 'name': 'blink%d' % ident, 'mode': mode, 'wraploop': wrap, 'fps': 10, 'length': length, 'bones': [],
            'appearanceselections': [{'id': group_id, 'animation': [{'frame': f, 'value': v} for f, v in keys]}]}


def masked(kind):
    document = locked([group(kind)])
    puppet = document['puppet']
    puppet['clippingmasks'] = [{'id': 1, 'texture': 'mask', 'invert': False, 'hidemaskgeometry': False}]
    puppet['vertexislands'][0]['clippingmaskid'] = 1
    return document


def eye_clipped():
    document = locked([group()])
    puppet = document['puppet']
    puppet['clippingmasks'] = [{'id': 1, 'texture': 'bodymask', 'invert': False, 'hidemaskgeometry': False}]
    puppet['vertexislands'][1]['clippingmaskid'] = 1
    return document


def morphed(kind):
    document = locked([group(kind)])
    document['puppet']['blendshapes'] = [{'id': 1, 'name': 'wide', 'vertices': [{'id': v, 'offset': '3 1 0'} for v in (2, 10, 11)]}]
    return document


def posed(kind, auto=False):
    document = automatic([group(kind)]) if auto else locked([group(kind)])
    document['puppet']['referencepose'] = [{'id': 2, 'alpha': 1, 'transform': '0.8 0.6 0 0 -0.6 0.8 0 0 0 0 1 0 4 2 0 1'}]
    return document


def without_groups(document):
    del document['puppet']['appearancegroups']
    return document


def grown(auto):
    document = automatic([group()]) if auto else locked([group()])
    document['editor']['textureorigin'] = '-100 70'
    return document


def offsets(kind):
    document = locked([group(kind)])
    for vertex in document['puppet']['vertices'][9:13]:
        vertex['offset'] = '1.5 -2.25 0'
    return document


def mixed():
    first, second = group('uv', order=(0, 1)), group('mesh')
    first['sourceislands'] = [21]
    second.update(id=6, name='mouth', reference=31, default=31, appearances=[{'id': 31, 'name': 'open', 'offset': '0 0',
                  'shapes': [shape(EYES[2])], 'vertexislands': [22]}])
    return locked([first, second], [clip([(1, 12)]), clip([(0, 12), (2, 11)], ident=2)])


def bare_appearance(kind, change):
    first = group(kind)
    change(first['appearances'][2])
    return locked([first])


def bare_group():
    first = group()
    first['vertexislands'] = []
    return locked([first])


def faceless(kind):
    document = locked([group(kind)])
    document['puppet']['faces'] = []
    return document


def far_weights():
    document = locked([group('mesh')])
    for vertex in document['puppet']['vertices'][13:17]:
        vertex['weights'] = '0 0 0 0'
    return document


def lidded(document, parent=1):
    """a third bone's part over all the drawings, its heights start from the drawing below that WE counts as shown"""
    puppet = document['puppet']
    puppet['bones'].append({'id': 3, 'name': 'lid', 'origin': '2 -6 0', 'angles': '0 0 0', 'parent': parent, 'priority': 2})
    quad((118, 14, 40, 14), 3, 23, puppet['vertices'], puppet['faces'], 2)
    puppet['vertexislands'].append({'id': 23, 'name': '', 'clippingmaskid': 0})
    puppet['virtualshadowgeometry'] = True
    return document


def two_groups(kind):
    first, second = group(kind, order=(0, 1)), group('mesh')
    if kind == 'uv':
        first['sourceislands'] = [21]
    second.update(id=6, name='mouth', reference=33, default=33, appearances=[
        {'id': 33, 'name': 'open', 'offset': '0 0', 'shapes': [shape(EYES[2])], 'vertexislands': [22]}])
    return locked([first, second], grid=2)


CASES = {
    'uv_locked': lambda: locked([group()]),
    'uv_grid': lambda: locked([group()], grid=3),
    'uv_default': lambda: locked([group(default=13)]),
    'uv_order': lambda: locked([group(order=(2, 0, 1))]),
    'uv_fraction': lambda: locked([group(offsets={1: (40.3, 2.7), 2: (84.1, 9.9)})]),
    'uv_clip': lambda: locked([group()], [clip([(1, 12), (3, 13)])]),
    'uv_clip_wrap': lambda: locked([group()], [clip([(0, 13), (2, 11), (2, 12)], wrap=True)]),
    'uv_clip_single': lambda: locked([group()], [clip([(3, 13), (1, 12)], mode='single')]),
    'uv_clip_empty': lambda: locked([group()], [clip([])]),
    'uv_morph': lambda: morphed('uv'),
    'uv_masked': lambda: masked('uv'),
    'uv_eye_clipped': eye_clipped,
    'uv_posed': lambda: posed('uv'),
    'uv_offsets': lambda: offsets('uv'),
    'uv_origin': lambda: grown(False),
    'uv_shadow': lambda: locked([group()], virtualshadowgeometry=True),
    'mesh_locked': lambda: locked([group('mesh')]),
    'mesh_grid': lambda: locked([group('mesh')], grid=3),
    'mesh_fraction': lambda: locked([group('mesh', offsets={1: (40.3, 2.7), 2: (84.1, 9.9)})]),
    'mesh_clip': lambda: locked([group('mesh', default=12)], [clip([(1, 11), (3, 13)])]),
    'mesh_unweighted': far_weights,
    'mesh_morph': lambda: morphed('mesh'),
    'mesh_masked': lambda: masked('mesh'),
    'mesh_posed': lambda: posed('mesh'),
    'mesh_offsets': lambda: offsets('mesh'),
    'mesh_shadow': lambda: locked([group('mesh')], virtualshadowgeometry=True),
    'mixed': mixed,
    'uv_shadow_lid': lambda: lidded(locked([group()], grid=2)),
    'mesh_shadow_lid': lambda: lidded(locked([group('mesh')], grid=2)),
    'mesh_shadow_lid_moved': lambda: lidded(locked([group('mesh', offsets={1: (30.5, -4), 2: (90, 16)})], grid=3)),
    'mesh_shadow_lid_order': lambda: lidded(locked([group('mesh', order=(2, 1, 0), default=12)], grid=2)),
    'mixed_shadow_lid': lambda: lidded(two_groups('uv')),
    'mesh_shadow_two': lambda: lidded(two_groups('mesh')),
    'scene_mesh': lambda: locked([group('mesh', default=12)]),
    'scene_uv_clip': lambda: locked([group()], [clip([(0, 12)])]),
    'scene_mesh_clip': lambda: locked([group('mesh')], [clip([(0, 13)])]),
    'empty_groups': lambda: locked([]),
    'auto_uv': lambda: automatic([group()]),
    'auto_uv_bare': lambda: automatic([group()], weights=None),
    'auto_uv_fraction': lambda: automatic([group(offsets={1: (40.3, 2.7), 2: (84.1, 9.9)})]),
    'auto_uv_clip': lambda: automatic([group()], clips=[clip([(1, 12), (3, 13)])]),
    'auto_origin': lambda: grown(True),
    'auto_mesh': lambda: automatic([group('mesh')]),
    'auto_mesh_bare': lambda: automatic([group('mesh')], weights=None),
    'auto_mesh_named': lambda: automatic([group('mesh')], samples([(50, 60, 1), (135, 30, 2)], {'group': 5, 'appearance': 12})),
    'plain_posed': lambda: without_groups(posed('uv', True)),
    'plain_locked_posed': lambda: without_groups(posed('uv')),
    'auto_posed': lambda: posed('uv', True),
    'auto_mesh_posed': lambda: posed('mesh', True),
    'mesh_no_islands': lambda: bare_appearance('mesh', lambda a: a.update(vertexislands=[])),
    'mesh_lost_island': lambda: bare_appearance('mesh', lambda a: a.update(vertexislands=[99])),
    'uv_no_shapes': lambda: bare_appearance('uv', lambda a: a.update(shapes=[])),
    'uv_no_islands': bare_group,
    'uv_no_faces': lambda: faceless('uv'),
    'mesh_no_faces': lambda: faceless('mesh'),
    'plain_no_faces': lambda: without_groups(faceless('uv')),
}


# a generated mesh without weights has no parts to switch; appearances without geometry (same message as WE); a puppet
# without faces is an automatic mesh in WE too (mesh_no_faces, plain_no_faces compile)
REFUSED = {'auto_uv_bare', 'mesh_no_islands', 'mesh_lost_island', 'uv_no_shapes', 'uv_no_islands', 'uv_no_faces'}


def prepare(work):
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
    png = os.path.join(work, 'materials', 'sheet.png')
    tex = os.path.join(work, 'materials', 'sheet.tex')
    if not os.path.exists(tex):
        pixels = np.zeros((H, W, 4), np.uint8)
        for (x, y, w, h), color in zip([BODY] + EYES, ((200, 120, 60), (230, 40, 40), (40, 210, 60), (40, 60, 230))):
            pixels[y:y + h, x:x + w] = [*color, 255]
        Image.fromarray(pixels, 'RGBA').save(png)
        options = os.path.join(work, 'sheet.tex-json')
        json.dump({'format': 'rgba8888'}, open(options, 'w'))
        subprocess.run([COMPILE, 'tex', png, tex, options], check=True, capture_output=True)
        for name, (x, y, w, h) in (('mask', EYES[1]), ('bodymask', BODY)):
            mask = np.zeros((H, W, 4), np.uint8)
            mask[y:y + h, x:x + w] = 255
            Image.fromarray(mask, 'RGBA').save(os.path.join(work, 'materials', name + '.png'))
    return png


def run(work, png, name):
    src = os.path.join(work, 'models', name + '.json')
    json.dump(CASES[name](), open(src, 'w'), indent=1)
    real, mine = (os.path.join(work, 'out', name + end) for end in ('.mdl', '.mine.mdl'))
    if os.path.exists(mine):
        os.unlink(mine)
    said = ''
    if not os.path.exists(real) or os.environ.get('APP_RECOMPILE') or name in REFUSED:
        done = subprocess.run([COMPILE, 'mdl', src, real], capture_output=True, text=True,
                              env=dict(os.environ, WE_COMPILE_CWD_ROOT='1', WE_WINEDEBUG='+debugstr'))
        messages = [line.split('OutputDebugStringA ', 1)[1].strip('"').replace('\\n', '')
                    for line in (done.stdout + done.stderr).splitlines() if 'OutputDebugStringA ' in line]
        said = messages[-1] if messages else (done.stdout + done.stderr).strip()[-160:]
    ours = subprocess.run([TOOL, 'mdl', src, mine, png], capture_output=True, text=True)
    if not os.path.exists(real) and not os.path.exists(mine):
        message = ours.stderr.strip().splitlines()[-1].removeprefix('puppet compiler: ') if ours.stderr.strip() else ''
        if message != said:
            return name, False, 'both refuse, WE says "%s", ours "%s"' % (said, message)
        return name, name in REFUSED, 'both refuse: ' + said
    if not os.path.exists(real) or not os.path.exists(mine):
        return name, False, 'no output: real %s, ours %s | %s | %s' % (os.path.exists(real), os.path.exists(mine), said, ours.stderr.strip()[-160:])
    a, b = open(real, 'rb').read(), open(mine, 'rb').read()
    if a == b:
        return name, True, 'identical'
    first = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
    return name, False, 'DIFFERS at %d (%d / %d bytes)' % (first, len(a), len(b))


def fixtures(work, names):
    print('#pragma once\n\n// compile_appearances.py --fixtures: sources, and size and FNV-1a of what the real 2.9.50 compiler makes of them')
    print('struct AppearanceFixture {\n    const char* name;\n    size_t size;\n    uint64_t hash;\n    const char* source;\n};\n')
    print('inline const AppearanceFixture APPEARANCE_FIXTURES[] = {')
    for name in names:
        data = open(os.path.join(work, 'out', name + '.mdl'), 'rb').read()
        value = 0xCBF29CE484222325
        for byte in data:
            value = ((value ^ byte) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
        print('    { "%s", %d, 0x%xULL, R"json(%s)json" },' % (name, len(data), value, json.dumps(CASES[name](), separators=(',', ':'))))
    print('};')


def scene(work, out):
    """rows from the top: uv group on its third drawing, mesh group on the second, the same two by a clip that holds drawing 2 / 3"""
    for sub in ('models', 'materials'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    shutil.copy(os.path.join(work, 'materials', 'sheet.tex'), os.path.join(out, 'materials', 'sheet.tex'))
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled',
                           'shader': 'genericimage4', 'textures': ['sheet']}]}, open(os.path.join(out, 'materials', 'sheet.json'), 'w'))
    objects = []
    for row, name in enumerate(('uv_default', 'scene_mesh', 'scene_uv_clip', 'scene_mesh_clip')):
        shutil.copy(os.path.join(work, 'out', name + '.mdl'), os.path.join(out, 'models', name + '.mdl'))
        json.dump({'material': 'materials/sheet.json', 'puppet': 'models/%s.mdl' % name, 'width': W, 'height': H},
                  open(os.path.join(out, 'models', name + '.json'), 'w'))
        objects.append({'id': 90 + row, 'name': name, 'image': 'models/%s.json' % name, 'origin': '960 %d 0' % (945 - 270 * row),
                        'scale': '2 2 1', 'angles': '0 0 0', 'size': '%d %d' % (W, H), 'visible': True})
        if name.endswith('clip'):
            objects[-1]['animationlayers'] = [{'additive': False, 'animation': 1, 'blend': 1.0, 'blendin': False, 'blendout': False,
                                               'blendtime': 0.5, 'id': 190 + row, 'name': 'a', 'rate': 1.0, 'visible': True}]
    json.dump({'version': 3, 'camera': {'center': '0 0 -1', 'eye': '0 0 0', 'up': '0 1 0'},
               'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0.1 0.1 0.1', 'bloom': False,
                           'camerafade': False, 'cameraparallax': False}, 'objects': objects}, open(os.path.join(out, 'scene.json'), 'w'))
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'appearances', 'general': {'properties': {}}},
              open(os.path.join(out, 'project.json'), 'w'))


def main():
    if sys.argv[1:2] == ['--scene']:
        return scene(sys.argv[2], sys.argv[3])
    if sys.argv[1:2] == ['--fixtures']:
        return fixtures(sys.argv[2], sys.argv[3:])
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'appearance_work')
    png = prepare(work)
    names = [n for n in CASES if len(sys.argv) < 3 or n in sys.argv[2:]]
    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda name: run(work, png, name), names))
    for name, _, text in results:
        print('%-18s %s' % (name, text))
    print('%d of %d match' % (sum(ok for _, ok, _ in results), len(results)))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""WE 2.9 vertex colours: a cube with one colour per corner (OBJ `v x y z r g b`) through the real resourcecompiler64 with
`"vertexcolors": true` (format bit 0x8000000, four RGBA bytes after the UVs), shown with generic4 in a lit perspective scene.

    vertex_colors.py make <outdir> [--off] [--unlit] [--alpha]

`--off` leaves the material's VERTEXCOLOR combo at 0 (the colours are in the mesh but unused), `--unlit` sets LIGHTING 0,
`--alpha` gives two corners alpha 0.25 (OBJ has no alpha: the bytes are patched after the compile) and blends translucent.
Render with `render_we.py` (WE_INSTALL=we29) and `render_ours.sh` (LWE_WORKSHOP_DIR=<parent of outdir>).
"""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_obj  # noqa: E402

COLOURS = [(1, 0, 0), (0, 1, 0), (0, 0, 1), (1, 1, 0), (0, 1, 1), (1, 0, 1), (0.5, 0.25, 0.75), (1, 1, 1)]


def compile_cube(out_mdl):
    work = tempfile.mkdtemp()
    try:
        folder = os.path.join(work, 'models', 'vc')
        os.makedirs(folder)
        os.makedirs(os.path.join(work, 'materials'))
        lines = compile_obj.cube().split('\n')
        corner = 0
        for i, line in enumerate(lines):
            if line.startswith('v '):
                lines[i] = line + ' %g %g %g' % COLOURS[corner]
                corner += 1
        open(os.path.join(folder, 'vc.obj'), 'w').write('\n'.join(lines))
        open(os.path.join(folder, 'vc.json'), 'w').write('{"normals": true, "tangentspace": true, "vertexcolors": true}')
        open(os.path.join(folder, 'cube.mtl'), 'w').write('newmtl red\nKd 0.8 0.2 0.2\n')
        subprocess.run([os.path.join(HERE, '..', 'wine', 'we_compile.sh'), 'mdl', os.path.join(folder, 'vc.obj'), out_mdl],
                       check=True, capture_output=True)
    finally:
        shutil.rmtree(work)


def patch_alpha(path):
    data = bytearray(open(path, 'rb').read())
    k = data.index(b'\0') + 1 + 12
    k = data.index(b'\0', k) + 1
    flags = struct.unpack_from('<I', data, k)[0]
    k += 4 + (4 if flags & 2 else 0) + 24
    fmt, size = struct.unpack_from('<II', data, k)
    assert fmt & 0x8000000, hex(fmt)
    stride = 52
    for vertex in range(size // stride):
        position = struct.unpack_from('<3f', data, k + 8 + vertex * stride)
        if position[0] > 0 and position[1] > 0:
            data[k + 8 + vertex * stride + stride - 1] = 64
    open(path, 'wb').write(data)


def make(out, off=False, unlit=False, alpha=False):
    os.makedirs(out + '/models/vc', exist_ok=True)
    os.makedirs(out + '/materials/models/vc', exist_ok=True)
    compile_cube(out + '/models/vc/vc.mdl')
    if alpha:
        patch_alpha(out + '/models/vc/vc.mdl')
    combos = {'VERTEXCOLOR': 0 if off else 1, 'LIGHTING': 0 if unlit else 1}
    json.dump({'passes': [{'blending': 'translucent' if alpha else 'normal', 'cullmode': 'normal', 'depthtest': 'enabled',
                           'depthwrite': 'enabled', 'shader': 'generic4', 'combos': combos,
                           'constantshadervalues': {'roughness': 0.6, 'metallic': 0.0}, 'textures': ['util/white']}]},
              open(out + '/materials/models/vc/red.json', 'w'), indent=1)
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'vertex colours', 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    objects = [
        {'id': 1, 'name': 'cube', 'model': 'models/vc/vc.mdl', 'origin': '0 0 0', 'angles': '0.5 0.7 0', 'scale': '1 1 1',
         'visible': True},
        {'id': 2, 'name': 'l1', 'light': 'lpoint', 'color': '1 0.95 0.9', 'intensity': 2.0, 'radius': 20.0,
         'origin': '2 3 4', 'visible': True},
    ]
    json.dump({'version': 3, 'camera': {'center': '0 0 0', 'eye': '0 0 5', 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': 50.0, 'nearz': 0.01, 'farz': 1000.0,
                           'clearcolor': '0.15 0.15 0.15', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '0.3 0.3 0.3', 'skylightcolor': '0.4 0.4 0.5'},
               'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 3 and a[1] == 'make':
        make(a[2], '--off' in a, '--unlit' in a, '--alpha' in a)
    else:
        sys.exit(__doc__)

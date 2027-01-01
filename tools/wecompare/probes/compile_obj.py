#!/usr/bin/env python3
"""compile_obj.py [work dir]: Wavefront .obj files through the real resourcecompiler64.exe -mdl (the 3D import of the editor:
models/<name>/<name>.obj next to its .mtl) and a dump of what came out (MDLV0026 static models since 2.9). Cases vary the position / size,
missing normals and texture coordinates, materials, polygons.
"""
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')

CUBE_V = [(-1, -1, -1), (1, -1, -1), (1, 1, -1), (-1, 1, -1), (-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)]
CUBE_F = [(1, 2, 3, 4), (5, 8, 7, 6), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 8, 4), (5, 1, 4, 8)]


def cube(scale=1.0, offset=(0, 0, 0), normals=True, uvs=True, material='red', lib=True, tris=False):
    out = []

    if lib:
        out.append('mtllib cube.mtl')

    out.append('o cube')
    out += ['v %g %g %g' % tuple(c * scale + o for c, o in zip(v, offset)) for v in CUBE_V]

    if uvs:
        out += ['vt 0 0', 'vt 1 0', 'vt 1 1', 'vt 0 1']

    if normals:
        out += ['vn 0 0 -1', 'vn 0 0 1', 'vn 0 -1 0', 'vn 1 0 0', 'vn 0 1 0', 'vn -1 0 0']

    if material:
        out.append('usemtl ' + material)

    for i, q in enumerate(CUBE_F):
        def corner(k):
            return '/'.join([str(q[k])] + ([str(k + 1)] if uvs else ([''] if normals else []))
                            + ([str(i + 1)] if normals else []))

        if tris:
            out.append('f ' + ' '.join(corner(k) for k in (0, 1, 2)))
            out.append('f ' + ' '.join(corner(k) for k in (0, 2, 3)))
        else:
            out.append('f ' + ' '.join(corner(k) for k in range(4)))

    return '\n'.join(out) + '\n'


def two_materials():
    text = cube(tris=True).replace('usemtl red\n', 'usemtl red\n')
    lines = text.split('\n')
    at = max(i for i, l in enumerate(lines) if l.startswith('f '))
    lines.insert(at - 5, 'usemtl blue')
    return '\n'.join(lines)


MIRROR = cube().replace('vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1', 'vt 1 0\nvt 0 0\nvt 0 1\nvt 1 1')
SMOOTH = cube().replace('vn 0 0 -1', 'vn 0.3 0.1 -0.9')

TRAPEZOID = '''mtllib cube.mtl
o t
v 0 0 0
v 2 0 0
v 1.5 1 0
v 0.2 1 0
vt 0 0
vt 1 0
vt 1 1
vt 0 1
vn 0 0 1
usemtl red
f 1/1/1 2/2/1 3/3/1 4/4/1
'''
FAN = '''mtllib cube.mtl
o f
v 0 0 0
v 1 0 0
v 1 1 0.2
v 0 1 0
v -1 1 0
v -1 0 0.3
vt 0.5 0.5
vt 1 0.5
vt 1 1
vt 0.5 1
vt 0 1
vt 0 0.5
vn 0 0 1
usemtl red
f 1/1/1 2/2/1 3/3/1
f 1/1/1 3/3/1 4/4/1
f 1/1/1 4/4/1 5/5/1
f 1/1/1 5/5/1 6/6/1
'''

CASES = {
    'cube': cube(),
    'big': cube(5.0, (10, 20, 30)),
    'nonormal': cube(normals=False),
    'nouv': cube(uvs=False),
    'bare': cube(normals=False, uvs=False, material='', lib=False),
    'tris': cube(tris=True),
    'twomat': two_materials(),
    'nomat': cube(material='', lib=False),
}


MTL = {'textured': 'newmtl red\nKd 0.8 0.2 0.2\nmap_Kd tex one.png\n',
       'texdir': 'newmtl red\nKd 0.8 0.2 0.2\nmap_Kd maps/Wood-01.JPG\n',
       'normalmap': 'newmtl red\nKd 0.8 0.2 0.2\nmap_Kd col.png\nmap_Bump -bm 1 nrm.png\nnorm nrm2.png\n',
       'twotex': 'newmtl red\nmap_Kd a.png\nnewmtl blue\nmap_Kd a.png\n'}
JSON = {'plain': '{}', 'normalsonly': '{"normals": true}', 'tangentsonly': '{"tangentspace": true}'}
CASES.update({'textured': cube(), 'texdir': cube(), 'normalmap': cube(), 'twotex': two_materials(), 'trapezoid': TRAPEZOID, 'fan': FAN, 'mirror': MIRROR, 'smoothn': SMOOTH, 'plain': cube(), 'normalsonly': cube(), 'tangentsonly': cube()})


def dump(path):
    d = open(path, 'rb').read()
    out = ['%d bytes' % len(d)]
    k = d.index(b'\0') + 1
    head = struct.unpack_from('<III', d, k)
    out.append('after magic: %s' % (head,))
    k += 12
    n = d.index(b'\0', k)
    out.append('material %r' % d[k:n].decode())
    k = n + 1
    out.append('u32 %d, bbox %s' % (struct.unpack_from('<I', d, k)[0], [round(x, 4) for x in struct.unpack_from('<6f', d, k + 4)]))
    k += 28
    fmt, vb = struct.unpack_from('<II', d, k)
    out.append('format %#x vertex bytes %d (%d vertices)' % (fmt, vb, vb // 48))
    v = struct.unpack_from('<%df' % (vb // 4), d, k + 8)
    for i in range(0, min(len(v), 12 * 3), 12):
        out.append('  v%d %s' % (i // 12, [round(x, 4) for x in v[i:i + 12]]))
    ib, = struct.unpack_from('<I', d, k + 8 + vb)
    idx = struct.unpack_from('<%dH' % (ib // 2), d, k + 12 + vb)
    out.append('indices %d: %s' % (len(idx), list(idx[:12])))
    out.append('tail %s' % d[k + 12 + vb + ib:].hex())
    return out


def main():
    work = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_obj'
    only = sys.argv[2:]
    for name, text in CASES.items():
        if only and name not in only:
            continue
        folder = os.path.join(work, 'models', name)
        os.makedirs(folder, exist_ok=True)
        os.makedirs(os.path.join(work, 'materials'), exist_ok=True)
        obj = os.path.join(folder, name + '.obj')
        open(obj, 'w').write(text)
        open(os.path.join(folder, name + '.json'), 'w').write(JSON.get(name, '{"normals": true, "tangentspace": true}'))
        open(os.path.join(folder, 'cube.mtl'), 'w').write(MTL.get(name, 'newmtl red\nKd 0.8 0.2 0.2\nnewmtl blue\nKd 0.2 0.2 0.8\n'))
        out = os.path.join(work, 'out', name + '.mdl')
        if os.path.exists(out):
            os.unlink(out)
        subprocess.run([COMPILE, 'mdl', obj, out], capture_output=True)
        print('== ' + name)
        if not os.path.exists(out):
            print('  no output')
            continue
        try:
            print('\n'.join('  ' + l for l in dump(out)))
        except Exception as failure:
            print('  dump failed: %s (%d bytes)' % (failure, os.path.getsize(out)))


if __name__ == '__main__':
    main()

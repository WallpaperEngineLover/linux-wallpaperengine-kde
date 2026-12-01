#!/usr/bin/env python3
"""morph_tail.py <real.mdl>...: the MDMP section (per mesh shapes) and the morph tail of the MDLA clips of a compiled model, as text"""
import struct
import subprocess
import sys

HERE = __import__('os').path.dirname(__import__('os').path.abspath(__file__))


def mesh_count(path):
    out = subprocess.run([sys.executable, HERE + '/mdl_dump.py', path], capture_output=True, text=True).stdout
    return int(out.split('meshes')[1].split()[0])


def show(path):
    a = open(path, 'rb').read()
    meshes = mesh_count(path)
    print(path.split('/')[-1], 'meshes', meshes)
    m = a.find(b'MDMP0001')
    if m > 0:
        p = m + 9
        nxt = struct.unpack_from('<I', a, p)[0]
        p += 4
        for mesh in range(meshes):
            shapes = struct.unpack_from('<H', a, p)[0]
            p += 2
            if not shapes:
                print('  MDMP mesh', mesh, 'no shapes')
                continue
            scale, slots = struct.unpack_from('<fI', a, p)
            p += 8
            print('  MDMP mesh', mesh, 'shapes', shapes, 'scale', scale, 'slots', slots)
            for s in range(shapes):
                ident = struct.unpack_from('<Q', a, p)[0]
                p += 8
                end = a.index(b'\0', p)
                name = a[p:end].decode()
                p = end + 1
                size = struct.unpack_from('<I', a, p)[0]
                p += 4
                offsets = struct.unpack_from('<%dh' % (size // 2), a, p)
                p += size
                tail = ''
                size2 = struct.unpack_from('<I', a, p)[0]
                p += 4
                normals = struct.unpack_from('<%dh' % (size2 // 2), a, p)
                p += size2
                print('    shape', ident, repr(name), 'offsets', [x for x in offsets][:30], 'normals', [x for x in normals][:30])
        print('  MDMP next', nxt, 'parsed to', p, 'file', len(a))
    # morph tail of the clips: after the bone tracks `00000000 00 01`; the last such mark before the MDMP whose parse ends at the box
    end = m if m > 0 else len(a)
    j = a.rfind(bytes.fromhex('000000000001'), 0, end)
    while j >= 0:
        try:
            q = j + 6
            lines = []
            for mesh in range(meshes):
                flag = struct.unpack_from('<I', a, q)[0]
                q += 4
                if flag == 0:
                    lines.append('    mesh %d no tracks' % mesh)
                    continue
                if flag != 1:
                    raise ValueError
                scale, count = struct.unpack_from('<fH', a, q)
                q += 6
                lines.append('    mesh %d scale %s tracks %d' % (mesh, scale, count))
                for t in range(count):
                    index, size = struct.unpack_from('<HI', a, q)
                    if size > 100000:
                        raise ValueError
                    floats = struct.unpack_from('<%df' % (size // 4), a, q + 6)
                    lines.append('      shape %d bytes %d %s' % (index, size, [round(x, 3) for x in floats[::6]]))
                    q += 6 + size
            print('  clip tail at', j)
            print('\n'.join(lines))
            print('    rest', a[q:q + 30].hex())
            break
        except (ValueError, struct.error):
            j = a.rfind(bytes.fromhex('000000000001'), 0, j)


for path in sys.argv[1:]:
    show(path)

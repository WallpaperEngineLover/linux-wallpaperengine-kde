#!/usr/bin/env python3
"""morph_probe.py <work dir> <case>...: compiles blend shape cases (compile_skel.morph_cases) with the real compiler and prints the morph parts of the output
(mesh flag, MDMP, the morph tail of every MDLA clip) as text."""
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel  # noqa: E402
import skel_fbx  # noqa: E402

COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


def real_compile(work, name, scene):
    folder = os.path.join(work, 'models', name)
    os.makedirs(folder, exist_ok=True)
    fbx = os.path.join(folder, name + '.fbx')
    open(fbx, 'wb').write(skel_fbx.build(scene))
    open(os.path.join(folder, name + '.json'), 'w').write('{"normals": true, "tangentspace": true%s}' % ('' if scene.get('noskin') else ', "skinning": true'))
    out = os.path.join(work, name + '.real.mdl')
    if os.path.exists(out):
        os.unlink(out)
    subprocess.run([COMPILE, 'mdl', fbx, out], capture_output=True)
    return open(out, 'rb').read() if os.path.exists(out) else None


def show_mdmp(d):
    i = d.find(b'MDMP0001')
    if i < 0:
        print('  no MDMP')
        return
    p = i + 8 + 1
    nxt, shapes = struct.unpack_from('<IH', d, p)
    scale, slots = struct.unpack_from('<fI', d, p + 6)
    print('  MDMP next %d shapes %d scale %.9g slots %d' % (nxt, shapes, scale, slots))
    p += 14
    for s in range(shapes):
        ident = struct.unpack_from('<Q', d, p)[0]
        p += 8
        end = d.index(b'\0', p)
        name = d[p:end].decode()
        p = end + 1
        size = struct.unpack_from('<I', d, p)[0]
        p += 4
        offs = struct.unpack_from('<%dh' % (size // 2), d, p)
        p += size
        size2 = struct.unpack_from('<I', d, p)[0]
        p += 4
        alphas = struct.unpack_from('<%dH' % (size2 // 2), d, p)
        p += size2
        print('  shape id %d name %r offsets %s alphas %s' % (ident, name, list(offs), list(alphas)))


def main():
    work = sys.argv[1]
    cases = compile_skel.cases()
    for name in sys.argv[2:]:
        d = real_compile(work, name, cases[name])
        print(name, len(d) if d else 'no output')
        if d:
            show_mdmp(d)
            m = d.find(b'MDMP0001')
            a = d.find(b'MDLA0006')
            print('  MDLA at', a, 'MDMP at', m)


if __name__ == '__main__':
    main()

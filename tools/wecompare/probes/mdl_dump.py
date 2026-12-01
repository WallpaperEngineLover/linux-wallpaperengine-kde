#!/usr/bin/env python3
"""mdl_dump.py <file.mdl> [<other.mdl>]: prints an MDLV0023 (+ MDLS0004, MDLA0006) file as text; with two files prints only the lines that differ.

The mesh part is the one every compile writes (format 0xf or 0x180000f: position, normal, tangent (w = handedness), [4 bone indices as u32,
4 weights], texture coordinates), the skeleton and the animation blocks are the ones resourcecompiler64 writes for an FBX scene.
"""
import struct
import sys


class Reader:
    def __init__(self, data):
        self.data, self.p = data, 0

    def take(self, n):
        out = self.data[self.p:self.p + n]
        self.p += n
        return out

    def u8(self):
        return self.take(1)[0]

    def u16(self):
        return struct.unpack('<H', self.take(2))[0]

    def u32(self):
        return struct.unpack('<I', self.take(4))[0]

    def i32(self):
        return struct.unpack('<i', self.take(4))[0]

    def f32(self):
        return struct.unpack('<f', self.take(4))[0]

    def floats(self, n):
        return struct.unpack('<%df' % n, self.take(4 * n))

    def text(self):
        end = self.data.index(b'\0', self.p)
        out = self.data[self.p:end].decode('latin1')
        self.p = end + 1
        return out

    def left(self):
        return len(self.data) - self.p


def g(values):
    return ' '.join('%.9g' % v for v in values)


def dump(data):
    r = Reader(data)
    out = []
    magic = r.text()
    out.append('magic ' + magic)
    fmt = r.u32()
    out.append('format 0x%x' % fmt)
    materials = r.u32()
    meshes = r.u32()
    out.append('materials %d meshes %d' % (materials, meshes))
    skinned = (fmt & 0x1800000) == 0x1800000
    for m in range(meshes):
        out.append('mesh %d material %s' % (m, r.text()))
        out.append('  zero %d' % r.u32())
        out.append('  bounds ' + g(r.floats(6)))
        vf = r.u32()
        vb = r.u32()
        stride = 80 if (vf & 0x1800000) == 0x1800000 else 48
        out.append('  vertexformat 0x%x bytes %d (%d vertices)' % (vf, vb, vb // stride))
        for v in range(vb // stride):
            raw = r.take(stride)
            f = struct.unpack('<%df' % (stride // 4), raw)
            if stride == 80:
                idx = struct.unpack('<4I', raw[40:56])
                out.append('  v%d p %s n %s t %s bi %s bw %s uv %s' % (v, g(f[0:3]), g(f[3:6]), g(f[6:10]), idx, g(f[14:18]), g(f[18:20])))
            else:
                out.append('  v%d p %s n %s t %s uv %s' % (v, g(f[0:3]), g(f[3:6]), g(f[6:10]), g(f[10:12])))
        ib = r.u32()
        wide = vb // stride > 65535
        n = ib // (4 if wide else 2)
        idx = struct.unpack('<%d%s' % (n, 'I' if wide else 'H'), r.take(ib))
        out.append('  indices ' + ' '.join(str(i) for i in idx))
        out.append('  tail ' + r.take(6).hex())
    if r.left() and r.data[r.p:r.p + 4] != b'MDLS':
        out.append('byte %d' % r.u8())
    while r.left() > 0:
        tag = r.text()
        out.append('block ' + tag)
        if tag == 'MDLS0004':
            out.append('  zero %d' % r.u32())
            bones = r.u32()
            out.append('  bones %d' % bones)
            for b in range(bones):
                name = r.text()
                flags, parent, size = r.u32(), r.i32(), r.u32()
                out.append('  bone %d %s flags %d parent %d' % (b, name, flags, parent))
                out.append('    matrix ' + g(r.floats(16)))
                out.append('    json %r' % r.text())
            attachments = r.u16()
            out.append('  attachments %d' % attachments)
            for a in range(attachments):
                out.append('    %s %d %d %s' % (r.text(), r.u32(), r.u32(), g(r.floats(16))))
            out.append('  zero byte %d' % r.u8())
            rules = r.u32()
            out.append('  blend rules %d' % rules)
            for _ in range(rules):
                out.append('    ' + ' '.join(str(r.u32()) for _ in range(4)))
                if False:
                    pass
            out.append('  ints %d ik %d' % (r.u16(), r.u16()))
            if r.u8():
                for b in range(bones):
                    out.append('  capsule %d %s' % (b, g(r.floats(19))))
            else:
                out.append('  no capsules')
            if r.u8():
                out.append('  hit order ' + ' '.join(str(r.u32()) for _ in range(bones)))
            else:
                out.append('  no hit order')
            if r.u8():
                out.append('  draw order ' + ' '.join(str(r.i32()) for _ in range(bones)))
            else:
                out.append('  no draw order')
            nxt = r.data.find(b'MDLA0006', r.p)
            if nxt < 0:
                nxt = len(r.data)
            out.append('  rest ' + r.take(nxt - r.p).hex())
        elif tag == 'MDLA0006':
            out.append('  zero %d' % r.u32())
            clips = r.u32()
            out.append('  clips %d' % clips)
            for c in range(clips):
                cid = struct.unpack('<Q', r.take(8))[0]
                name, mode = r.text(), r.text()
                fps, length, flags = r.f32(), r.u32(), r.u32()
                out.append('  clip %d id %d name %s mode %s fps %.9g length %d flags %d' % (c, cid, name, mode, fps, length, flags))
                tracks = r.u32()
                out.append('    tracks %d' % tracks)
                for t in range(tracks):
                    bone, size = r.u32(), r.u32()
                    frames = size // 36
                    out.append('    bone %d frames %d' % (bone, frames))
                    for f in range(frames):
                        out.append('      %d o %s a %s s %s' % (f, g(struct.unpack('<3f', r.take(12))), g(struct.unpack('<3f', r.take(12))), g(struct.unpack('<3f', r.take(12)))))
                out.append('    float tracks %d flags %d %d' % (r.u32(), r.u8(), r.u8()))
                out.append('    bounds ' + g(r.floats(6)))
                out.append('    flag %d events %d' % (r.u8(), r.u32()))
                if r.left() == 1:
                    out.append('    end %d' % r.u8())
        else:
            out.append('  rest ' + r.take(r.left()).hex())
    return out


def main():
    a = dump(open(sys.argv[1], 'rb').read())
    if len(sys.argv) == 2:
        print('\n'.join(a))
        return
    b = dump(open(sys.argv[2], 'rb').read())
    same = a == b
    print('IDENTICAL' if same else 'DIFFERENT')
    if not same:
        for i in range(max(len(a), len(b))):
            x = a[i] if i < len(a) else '<none>'
            y = b[i] if i < len(b) else '<none>'
            if x != y:
                print('- ' + x)
                print('+ ' + y)


if __name__ == '__main__':
    main()

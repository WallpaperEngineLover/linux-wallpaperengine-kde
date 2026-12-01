#!/usr/bin/env python3
"""Reads one case of the automatic skin weight oracle (the real editor's <name>_puppet.json and .mdl, made by
winvm/skin_case.sh): mesh vertices and triangles from the mdl, bones and the weight samples from the json.

    skin_oracle.py <case dir> <name>      prints a summary
"""
import json
import struct
import sys

import numpy as np


def cstr(data, offset):
    end = data.index(b'\x00', offset)
    return data[offset:end].decode('latin1'), end + 1


def read_mdl(path):
    """positions (n, 3), weights (n, 4) and bone indices (n, 4) of the first mesh, triangles (m, 3). Format 0x180000f has 80 byte
    vertices: position 3, normal 3, tangent 4, uv 2, blend indices 4 (uint), blend weights 4 (float)."""
    data = open(path, 'rb').read()
    tag, off = cstr(data, 0)
    fmt, per_mesh, count = struct.unpack_from('<III', data, off)
    off += 12
    for _ in range(per_mesh):
        _, off = cstr(data, off)
    flags = struct.unpack_from('<I', data, off)[0]
    off += 4
    if flags & 4:
        off += 4
    off += 24
    vfmt = struct.unpack_from('<I', data, off)[0]
    off += 4
    vbytes = struct.unpack_from('<I', data, off)[0]
    off += 4
    stride = 80
    n = vbytes // stride
    raw = np.frombuffer(data, dtype=np.uint8, count=vbytes, offset=off).reshape(n, stride)
    f32 = raw.view('<f4') if False else np.frombuffer(raw.tobytes(), dtype='<f4').reshape(n, stride // 4)
    off += vbytes
    ibytes = struct.unpack_from('<I', data, off)[0]
    off += 4
    idx = np.frombuffer(data, dtype='<u2', count=ibytes // 2, offset=off).reshape(-1, 3)
    pos = f32[:, 0:3]
    bi = np.frombuffer(raw[:, 48:64].tobytes(), dtype='<u4').reshape(n, 4)
    bw = f32[:, 16:20]
    return pos, bw, bi, idx, vfmt


def load(case, name):
    base = '%s/%s_puppet' % (case, name)
    pos, bw, bi, idx, vfmt = read_mdl(base + '.mdl')
    d = json.load(open(base + '.json'))
    bones = d['puppet']['bones']
    samples = d['puppet']['weights']
    lp = np.array([[float(t) for t in s['localpos'].split()] for s in samples])
    si = np.array([[int(t) for t in s['indices'].split()] for s in samples])
    sw = np.array([[float(t) for t in s['weights'].split()] for s in samples])
    org = np.array([[float(t) for t in b['origin'].split()] for b in bones])
    par = [b.get('parent', -1) for b in bones]
    ids = [b['id'] for b in bones]
    return dict(pos=pos, bw=bw, bi=bi, idx=idx, vfmt=vfmt, lp=lp, si=si, sw=sw, org=org, par=par, ids=ids)


if __name__ == '__main__':
    c = load(sys.argv[1], sys.argv[2])
    print('vertices', len(c['pos']), 'triangles', len(c['idx']), 'samples', len(c['lp']), 'bones', c['ids'], c['par'])
    print('mdl pos[:3]', c['pos'][:3].tolist(), 'sample lp[:3]', c['lp'][:3].tolist())
    print('mdl blend', c['bi'][:3].tolist(), c['bw'][:3].tolist(), 'format', hex(c['vfmt']))

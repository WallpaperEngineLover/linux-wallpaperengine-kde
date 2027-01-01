#!/usr/bin/env python3
"""Opacity and depth offset keys of a puppet's clip through the real resourcecompiler64.exe (we_compile.sh mdl) and
through lwe-editor-tool: both files have to be byte identical.

    compile_tracks.py <project>/models/<name>_puppet.json <picture> <work dir> [case name...]

The puppet needs one clip and two bones, the second a child of the first (a character sheet saved by the original's
editor). WE_INSTALL=we28 runs the 2.8.42 compiler.
"""
import copy
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool')


def keys(*points):
    handle = {'enabled': True, 'x': 1, 'y': 0}
    return [{'frame': f, 'value': v, 'back': dict(handle, x=-1), 'front': handle, 'lockangle': True, 'locklength': True}
            for f, v in points]


def curved(first, second):
    out = keys((0, first), (30, second))
    out[0]['front'] = {'enabled': True, 'x': 10, 'y': 0.5}
    return out


ONE = keys((0, 1.0))
# name -> (alpha, priorityoffset) of the root, then of the child
CASES = {
    'both_one': ((ONE, None), (ONE, None)),
    'one_none': ((ONE, None), (None, None)),
    'two_ones': ((keys((0, 1.0), (30, 1.0)), None), (ONE, None)),
    'curve_ones': ((curved(1.0, 1.0), None), (ONE, None)),
    'half': ((keys((0, 0.5)), None), (ONE, None)),
    'child_half': ((ONE, None), (keys((0, 0.5)), None)),
    'near_one': ((keys((0, 0.9999)), None), (ONE, None)),
    'nearer_one': ((keys((0, 0.9999999)), None), (ONE, None)),
    'above_one': ((keys((0, 1.0), (30, 1.00001)), None), (ONE, None)),
    'half_later': ((keys((0, 1.0), (30, 0.5)), None), (None, None)),
    'empty': (([], []), ([], [])),
    'depth_zero': ((ONE, keys((0, 0))), (ONE, None)),
    'depth_zeros': ((ONE, keys((0, 0), (30, 0))), (ONE, keys((0, 0)))),
    'depth_five': ((ONE, keys((0, 5))), (ONE, None)),
    'depth_mixed': ((ONE, keys((0, 5))), (ONE, keys((0, 0)))),
    'no_smoothing': ((ONE, None), (ONE, None)),
    'disabled_half': ((keys((0, 0.5)), None), (ONE, None)),
    'second_clip': ((ONE, None), (ONE, None)),
    'second_first': ((keys((0, 0.5)), None), (ONE, None)),
    'second_depth': ((ONE, None), (ONE, None)),
    'both_half': ((keys((0, 0.5)), keys((0, 3), (30, -2))), (keys((0, 0.25), (30, 0.995)), keys((0, 0.9), (30, 4)))),
    'snapped': ((keys((0, 0.5), (30, 0.99)), keys((0, 1), (30, 0.4))), (keys((0, 0.991)), keys((0, -0.9)))),
    'snap_only': ((keys((0, 0.9901)), keys((0, 0.99))), (keys((0, 2.0)), keys((0, -0.99)))),
    'below_zero': ((keys((0, -1.0), (30, 1)), None), (keys((0, 0.5)), None)),
    'posed': ((None, None), (None, None)),
    'posed_keys': ((ONE, None), (keys((0, 0.5)), None)),
}


def build(name, base):
    source = copy.deepcopy(base)
    if os.environ.get('WE_INSTALL') != 'we28':
        source['version'] = 'PUED0003'
    clip = source['animations'][0]
    order = [b['id'] for b in source['puppet']['bones']]
    tracks = sorted(clip['bones'], key=lambda t: order.index(t['id']))
    for track, (alpha, depth) in zip(tracks, CASES[name]):
        for key, value in (('alpha', alpha), ('priorityoffset', depth)):
            track.pop(key, None)
            if value is not None:
                track[key] = value
    if name.startswith('posed'):
        rest = '1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1'
        source['puppet']['referencepose'] = [{'id': order[0], 'alpha': 0.4, 'transform': rest}]
    if name == 'no_smoothing':
        clip['smoothing'] = 0
    if name == 'disabled_half':
        tracks[0]['enabled'] = False
    if name.startswith('second'):
        other = copy.deepcopy(clip)
        other['id'] = clip['id'] + 1000
        other['name'] = 'other'
        for track in other['bones']:
            track['alpha'] = keys((0, 1.0 if name == 'second_first' else 0.5))
            if name == 'second_depth':
                track['alpha'] = ONE
                track['priorityoffset'] = keys((0, 4))
        source['animations'].append(other)
    return source


def main():
    path, picture, work = (os.path.abspath(p) for p in sys.argv[1:4])
    base = json.load(open(path))
    project = os.path.dirname(os.path.dirname(path))

    def run(name):
        root = os.path.join(work, name)
        shutil.rmtree(root, ignore_errors=True)
        os.makedirs(root + '/models')
        shutil.copytree(project + '/materials', root + '/materials')
        src = f'{root}/models/case_puppet.json'
        json.dump(build(name, base), open(src, 'w'))
        real, ours = f'{work}/{name}.we.mdl', f'{work}/{name}.ours.mdl'
        for old in (real, ours):
            if os.path.exists(old):
                os.remove(old)
        subprocess.run([COMPILE, 'mdl', src, real], capture_output=True, env=dict(os.environ, WE_COMPILE_CWD_ROOT='1'))
        done = subprocess.run([TOOL, 'mdl', src, ours, picture], capture_output=True, text=True)
        if not os.path.exists(real):
            return name, 'the real compiler wrote nothing', False
        if not os.path.exists(ours):
            return name, 'ours refused: ' + done.stderr.strip(), False
        a, b = open(real, 'rb').read(), open(ours, 'rb').read()
        at = b.index(b'MDLV') + 44
        return name, f'{"same" if a == b else "DIFFERENT"}  WE {len(a)} flags {a[at + 2]:x}, ours {len(b)} flags {b[at + 2]:x}', a == b

    names = sys.argv[4:] or list(CASES)
    with ThreadPoolExecutor(3) as pool:
        results = list(pool.map(run, names))
    for name, text, _ in results:
        print(f'{name:14} {text}')
    good = sum(ok for *_, ok in results)
    print(f'{good} of {len(results)} identical')
    sys.exit(good != len(results))


main()

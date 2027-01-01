#!/usr/bin/env python3
"""Puppet bone physics step by step: a puppet whose bones each have other constraints is thrown around by a script that writes every
frame's time step, layer pose and bone matrices into localStorage, where `collect` finds them in the running process (start it next to
render_we.py, which needs SETTLE=8). The hidden unit test replays the same steps through stepPuppetBonePhysics.

    bone_physics.py make <outdir> [--old]        --old: the model as an MDLV0023 file, whose settings WE 2.9 converts when it loads it
    bone_physics.py collect <probe dir> <steps.json>
    LWE_BONE_PHYSICS_STEPS=<steps.json> tests "[.bonephysics]"
"""
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
KEY = 'bonephysics'
FRAMES = 56

BASE = {"a": "1 0 0", "gd": "0 -1 0", "ge": False, "ik": False, "la": False, "lamax": "0 0 0.6", "lamin": "0 0 -0.6", "layout": "simple",
        "lt": False, "ltmax": 100, "m": 20, "preset": "custom", "presetresponsiveness": 67, "r": True, "rax": False, "ray": False, "raz": True,
        "re": False, "rf": 20, "ri": 30, "rs": 200, "s": 60, "se": True, "t": False, "tax": True, "tay": True, "taz": False, "tf": 20, "ti": 30,
        "tm": 200, "ts": 200}
MOVING = {"r": False, "t": True}
FREE = {"rax": True, "ray": True}
CASES = {
    'one axis': {},
    'hinge': {"la": True, "lamin": "0 0 -0.3", "lamax": "0 0 0.2"},
    'three axes': FREE,
    'three axes limited': {**FREE, "la": True, "lamin": "-0.1 -0.2 -0.3", "lamax": "0.1 0.2 0.25"},
    'gravity': {"ge": True, "m": 60, "rs": 50},
    'rigid gravity': {"ge": True, "se": False, "re": True, "rf": 5},
    'rigid free': {**FREE, "se": False, "re": True, "rf": 3},
    'total limit': {"lt": True, "ltmax": 3, "rs": 600, "rf": 2},
    'loose': {"ri": 0, "rs": 900, "rf": 2},
    'stiff': {"rs": 4000, "rf": 60, "ri": 80},
    'moves': MOVING,
    'moves far': {**MOVING, "tm": 25, "ts": 900, "tf": 2, "ti": 5},
    'moves gravity': {**MOVING, "ge": True, "m": 5},
    'moves rigid': {**MOVING, "se": False, "re": True, "tf": 4},
    'moves on x': {**MOVING, "tay": False},
    'moves and turns': {"t": True, "ge": True, "m": 10},
}

SCRIPT = """'use strict';
const COUNT = %d, FRAMES = %d;
const rows = [];
let n = -1;
export function update(value) {
  n++;
  if (n > FRAMES) return value;
  if (n === 44) thisLayer.resetBonePhysicsSimulation();
  const bones = [];
  for (let i = 1; i <= COUNT; i++) bones.push([0, 1, 2, 4, 5, 6, 12, 13, 14].map(k => Number(thisLayer.getBoneTransform(i).m[k].toPrecision(6))));
  const turn = n < 2 ? 0 : n < 16 ? 40 : n < 30 ? 40 - (n - 16) * 6 : -70 + 25 * Math.sin(n);
  const tilt = n < 36 ? 0 : 15 * Math.sin(n * 0.7);
  const x = n < 8 ? 900 : n < 22 ? 1010 : n < 40 ? 1010 - (n - 22) * 9 : 850;
  const y = n < 12 ? 500 : 560;
  thisLayer.angles = new Vec3(tilt, tilt * 0.5, turn);
  rows.push({ dt: engine.frametime, angles: [tilt, tilt * 0.5, turn], origin: [x, y, 0], bones: bones });
  if (n === FRAMES) localStorage.set('%s', rows);
  return new Vec3(x, y, 0);
}"""


def physics_bones():
    bones = [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1, 'priority': 0, 'id': 0}]
    for k, (name, changes) in enumerate(CASES.items(), 1):
        bones.append({'name': name, 'origin': '%d %d 0' % (k * 10 - 80, 10), 'angles': '0 0 0', 'parent': 0, 'priority': k, 'id': k,
                      'constraints': BASE | changes})
    return bones


def compile_puppet(out, bones, extra, clips):
    work = out + '/.compile'
    for sub in ('models', 'materials'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    Image.fromarray(np.full((128, 256, 4), 255, np.uint8), 'RGBA').save(work + '/materials/puppet.png')
    json.dump({'format': 'rgba8888'}, open(work + '/materials/puppet.tex-json', 'w'))
    subprocess.run([COMPILE, 'tex', work + '/materials/puppet.png', out + '/materials/puppet.tex', work + '/materials/puppet.tex-json'],
                   check=True, stdout=subprocess.DEVNULL)
    shutil.copy(out + '/materials/puppet.tex', work + '/materials/puppet.tex')
    json.dump({'passes': [{'shader': 'genericimage4', 'textures': ['puppet'], 'blending': 'translucent'}]},
              open(work + '/materials/puppet.json', 'w'))
    vertices, faces, priorities = [], [], []
    for k in range(len(bones)):
        base = len(vertices)
        for x, y in ((0, 0), (1, 0), (0, 1), (1, 1)):
            px, py = (k % 16) * 14 + 2 + x * 10, 8 + y * 112
            vertices.append({'id': len(vertices), 'position': '%d %d 0' % (px - 128, py - 64), 'offset': '0 0 0',
                             'uvs': '%g %g' % (px / 256, 1 - py / 128), 'indices': '%d 0 0 0' % k, 'weights': '1 0 0 0'})
        faces += [[base, base + 1, base + 2], [base + 1, base + 3, base + 2]]
        priorities += [k, k]
    puppet = dict(texture='materials/puppet', material='puppet', bones=bones, vertices=vertices, faces=faces, facepriorities=priorities, **extra)
    document = {'version': 'PUED0003', 'skinning': True, 'puppet': puppet} | ({'animations': clips} if clips else {})
    json.dump(document, open(work + '/models/puppet.json', 'w'))
    done = subprocess.run([COMPILE, 'mdl', work + '/models/puppet.json', out + '/models/puppet.mdl'], capture_output=True, text=True)
    if not os.path.exists(out + '/models/puppet.mdl'):
        sys.exit(done.stdout[-800:] + done.stderr[-800:])
    shutil.rmtree(work)


def make_old(path):
    """MDLV0023 has no 8 byte appearance tail after the meshes"""
    data = open(path, 'rb').read()
    skeleton = data.index(b'MDLS')
    if data[:8] != b'MDLV0026' or data[skeleton - 8:skeleton] != bytes(8):
        sys.exit('not the MDLV0026 file this expects')
    following = struct.unpack_from('<I', data, skeleton + 9)[0] - 8
    open(path, 'wb').write(b'MDLV0023' + data[8:skeleton - 8] + data[skeleton:skeleton + 9] + struct.pack('<I', following) + data[skeleton + 13:])


def make(out, bones, extra, clips, script, old=False):
    out = os.path.abspath(out)
    compile_puppet(out, bones, extra, clips)
    if old:
        make_old(out + '/models/puppet.mdl')
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'disabled', 'depthwrite': 'disabled',
                           'shader': 'genericimage4', 'textures': ['puppet']}]}, open(out + '/materials/puppet.json', 'w'))
    json.dump({'material': 'materials/puppet.json', 'puppet': 'models/puppet.mdl', 'width': 256, 'height': 128},
              open(out + '/models/puppet_layer.json', 'w'))
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'bone physics', 'general': {'properties': {}}}, open(out + '/project.json', 'w'))
    layer = {'id': 90, 'name': 'puppet', 'image': 'models/puppet_layer.json', 'scale': '1 1 1', 'angles': '0 0 0', 'size': '256 128',
             'visible': True, 'origin': {'script': script, 'value': '900 500 0'}}
    if clips:
        layer['animationlayers'] = [{'additive': False, 'animation': 1, 'blend': 1.0, 'blendin': False, 'blendout': False, 'blendtime': 0.5,
                                     'id': 81, 'name': 'a', 'rate': 1.0, 'visible': True}]
    json.dump({'version': 3, 'camera': {'center': '0 0 -1', 'eye': '0 0 0', 'up': '0 1 0'},
               'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0.1 0.1 0.1', 'bloom': False,
                           'camerafade': False, 'cameraparallax': False}, 'objects': [layer]}, open(out + '/scene.json', 'w'), indent=1)


def stored_rows():
    """the value as WE keeps it in memory: LSKV0001 + JSON"""
    for pid in filter(str.isdigit, os.listdir('/proc')):
        try:
            if 'wallpaper64' not in open('/proc/%s/cmdline' % pid).read():
                continue
            with open('/proc/%s/maps' % pid) as maps, open('/proc/%s/mem' % pid, 'rb', 0) as memory:
                for line in maps:
                    span, rights = line.split()[:2]
                    start, end = (int(v, 16) for v in span.split('-'))
                    if not rights.startswith('rw') or end - start > 1 << 29:
                        continue
                    try:
                        memory.seek(start)
                        data = memory.read(end - start)
                    except OSError:
                        continue
                    for found in re.finditer(rb'LSKV0001(\[\{"dt".*?\}\])(?=[^,\]])', data, re.S):
                        try:
                            return json.loads(found[1])
                        except ValueError:
                            pass
        except (OSError, ValueError):
            continue
    return None


def collect(probe, target, raw=False):
    for _ in range(40):
        rows = stored_rows()
        if rows:
            break
        time.sleep(0.5)
    else:
        sys.exit('no running WE holds the recording')
    if raw:
        json.dump({'frames': rows}, open(target, 'w'))
        return
    model = open(probe + '/models/puppet.mdl', 'rb').read()
    physics = [m.decode() for m in re.findall(rb'\{"[^\0]*\}', model[model.index(b'MDLS'):])]
    if len(physics) != len(CASES):
        sys.exit('%d constraint texts for %d cases' % (len(physics), len(CASES)))
    json.dump({'names': list(CASES), 'physics': physics, 'frames': rows, 'version': int(model[4:8])}, open(target, 'w'))
    print(len(rows), 'frames, steps', min(r['dt'] for r in rows), 'to', max(r['dt'] for r in rows))


if __name__ == '__main__':
    if sys.argv[1:2] == ['make']:
        make(sys.argv[2], physics_bones(), {}, [], SCRIPT % (len(CASES), FRAMES, KEY), old='--old' in sys.argv)
    elif sys.argv[1:2] == ['collect']:
        collect(*sys.argv[2:4], raw='--raw' in sys.argv)
    else:
        sys.exit(__doc__)

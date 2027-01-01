#!/usr/bin/env python3
"""Puppet clip layers on top of each other: four puppets with three clips each (turns past half a circle, tilts, scales, moves) as
normal and additive layers of different blends, stepped with setFrame, bone matrices recorded like bone_physics.py does.

    clip_mix.py make <outdir>
    bone_physics.py collect <outdir> <we.json> --raw
    clip_mix.py compare <we.json> <ours.json | scenestorage .bin>
"""
import json
import math
import sys

import bone_physics
from bone_ik import both_rows
from bone_physics import KEY

# per puppet: (clip, blend, additive) from the bottom up
MIXES = {
    'half and half': ((1, 1.0, False), (2, 0.5, False)),
    'three blends': ((1, 0.8, False), (2, 0.35, False), (3, 0.6, False)),
    'additive': ((1, 1.0, False), (2, 0.7, True), (3, 0.4, True)),
    'additive below': ((3, 1.0, True), (2, 0.5, False), (1, 0.5, True)),
    'alone at half': ((2, 0.5, False),),
    'additive alone': ((2, 1.0, True),),
}

SCRIPT = """'use strict';
const PUPPETS = %d, FRAMES = 44, rows = [];
let n = -1;
export function update(value) {
  n++;
  if (n > FRAMES) return value;
  const bones = [];
  for (let p = 0; p < PUPPETS; p++) {
    const layer = thisScene.getLayerByID(String(90 + p));
    for (let i = 0; i < 3; i++) { const m = layer.getLocalBoneTransform(i).m; bones.push([0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14].map(k => Number(m[k].toPrecision(6)))); }
    for (let a = 0; a < layer.getAnimationLayerCount(); a++) { const clip = layer.getAnimationLayer(a); clip.rate = 0; clip.setFrame((n * 0.7 * (a + 1)) %% 24); }
  }
  rows.push({ dt: engine.frametime, bones: bones });
  if (n === FRAMES) localStorage.set('%s', rows);
  return value;
}"""


def clips():
    def keys(size, phase, base=0.0):
        return [{'frame': f, 'value': base + size * math.sin(f * 0.6 + phase)} for f in range(0, 25, 3)]

    def track(bone, turn, tilt, scale, move, phase):
        return {'id': bone, 'angles': {'c0': keys(tilt, phase), 'c1': keys(tilt, phase + 1), 'c2': keys(turn, phase + 2)},
                'origin': {'c0': keys(move, phase), 'c1': keys(move, phase + 3)},
                'scale': {'c0': keys(scale, phase, 1.0), 'c1': keys(scale, phase + 1, 1.0), 'c2': [{'frame': 0, 'value': 1.0}]}}
    sizes = ((0.8, 0.0, 0.0, 6), (2.9, 0.4, 0.3, 4), (1.5, 1.1, 0.2, 9))
    return [{'id': i + 1, 'name': 'a%d' % (i + 1), 'mode': 'loop', 'fps': 10, 'length': 24,
             'bones': [track(b, *size, i + b) for b in (1, 2)]} for i, size in enumerate(sizes)]


def make(out):
    bones = [{'name': 'b%d' % k, 'origin': '%d %d 0' % (k * 30, k * 5), 'angles': '0 0 0', 'parent': k - 1, 'priority': k, 'id': k} for k in range(3)]
    bone_physics.make(out, bones, {}, clips(), 'x')
    scene = json.load(open(out + '/scene.json'))
    base = scene['objects'][0]
    scene['objects'] = []
    for p, mix in enumerate(MIXES.values()):
        scene['objects'].append(base | {
            'id': 90 + p, 'name': 'puppet%d' % p, 'origin': '%d 500 0' % (200 + 280 * p), 'animationlayers': [
                {'additive': additive, 'animation': clip, 'blend': blend, 'blendin': False, 'blendout': False, 'blendtime': 0.5, 'id': 200 + p * 10 + k,
                 'name': 'l%d' % k, 'rate': 1.0, 'visible': True} for k, (clip, blend, additive) in enumerate(mix)]})
    scene['objects'].append(base | {'id': 300, 'name': 'runner', 'animationlayers': [], 'origin': {'script': SCRIPT % (len(MIXES), KEY), 'value': '900 900 0'}})
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)


def compare(we, ours):
    a, b = both_rows(we, ours)
    for p, name in enumerate(MIXES):
        worst, first = [0, 0], None
        for n, (r, q) in enumerate(zip(a, b)):
            for bone in range(p * 3, p * 3 + 3):
                d = [abs(u - v) for u, v in zip(r['bones'][bone], q['bones'][bone])]
                worst = [max(worst[0], *d[:9]), max(worst[1], *d[9:])]
                if first is None and (max(d[:9]) > 0.002 or max(d[9:]) > 0.02):
                    first = n, bone - p * 3
        print('%-16s axes %.5f origin %.4f%s' % (name, *worst, '' if first is None else '  differs from frame %d at bone %d' % first))


if __name__ == '__main__':
    if sys.argv[1:2] == ['make']:
        make(sys.argv[2])
    elif sys.argv[1:2] == ['compare']:
        compare(*sys.argv[2:4])
    else:
        sys.exit(__doc__)

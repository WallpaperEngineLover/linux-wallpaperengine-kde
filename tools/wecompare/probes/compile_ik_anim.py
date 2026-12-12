#!/usr/bin/env python3
"""Puppets with `controllers` and `animations` through the real resourcecompiler64.exe and lwe-editor-tool: every MDLA
clip carries one track per controller after the bone tracks (keys from the animation's own `controllers` list, else the
controller's rest values). Both files have to be byte identical.

    compile_ik_anim.py [work dir [case name...]]
"""
import json
import os
import subprocess
import sys

import compile_ik as base


def keys(*pairs):
    return [{'frame': f, 'value': v} for f, v in pairs]


def anim(clip_id=1, length=10, bone_tracks=None, controllers=None, mode='loop', **extra):
    out = {'id': clip_id, 'name': 'a%d' % clip_id, 'mode': mode, 'fps': 10, 'length': length,
           'bones': bone_tracks if bone_tracks is not None else [{'id': 1, 'angles': {'c2': keys((0, 0.0), (length, 0.5))}}]}
    if controllers is not None:
        out['controllers'] = controllers
    out.update(extra)
    return out


ARM = {'controllers': [base.ctrl(3, 0, '30 6 0')], 'iksets': base.ik([base.chain(3, [1, 2, 3])], sub=1, root=1)}
POLE = {'controllers': [base.ctrl(3, 1, '10 30 0'), base.ctrl(3, 0, '30 6 0')],
        'iksets': base.ik([base.chain(3, [1, 2, 3])], sub=1, root=1)}
ROT = {'controllers': [base.ctrl(3, 0, '50 7 3', '0.3 0.2 0.1')], 'iksets': base.ik([base.chain(3, [1, 2, 3])], sub=1, root=1)}


def merged(rig, **extra):
    out = json.loads(json.dumps(rig))
    out.update(extra)
    return out


CASES = {
    'plain': (base.bones(4), merged(ARM, animations=[anim()])),
    'pole_plain': (base.bones(4), merged(POLE, animations=[anim()])),
    'rotated_plain': (base.bones(4), merged(ROT, animations=[anim()])),
    'keyed_origin': (base.bones(4), merged(ARM, animations=[anim(controllers=[
        {'id': 3, 'type': 0, 'origin': {'c0': keys((0, 0.0), (10, 20.0)), 'c1': keys((5, -4.0))}}])])),
    'keyed_angles': (base.bones(4), merged(ROT, animations=[anim(controllers=[
        {'id': 3, 'type': 0, 'angles': {'c2': keys((0, 0.0), (10, 1.0))}}])])),
    'keyed_disabled': (base.bones(4), merged(ARM, animations=[anim(controllers=[
        {'id': 3, 'type': 0, 'enabled': False, 'origin': {'c0': keys((0, 0.0), (10, 20.0))}}])])),
    'keyed_pole': (base.bones(4), merged(POLE, animations=[anim(controllers=[
        {'id': 3, 'type': 1, 'origin': {'c1': keys((0, 0.0), (10, 5.0))}}])])),
    'keyed_unknown': (base.bones(4), merged(ARM, animations=[anim(controllers=[
        {'id': 2, 'type': 0, 'origin': {'c0': keys((0, 0.0), (10, 20.0))}}])])),
    'keyed_wrong_type': (base.bones(4), merged(ARM, animations=[anim(controllers=[
        {'id': 3, 'type': 1, 'origin': {'c0': keys((0, 0.0), (10, 20.0))}}])])),
    'no_keys_entry': (base.bones(4), merged(ARM, animations=[anim(controllers=[{'id': 3, 'type': 0}])])),
    'two_clips': (base.bones(4), merged(POLE, animations=[anim(1, 6), anim(2, 12, controllers=[
        {'id': 3, 'type': 0, 'origin': {'c0': keys((0, 0.0), (12, 9.0))}}])])),
    'wraploop': (base.bones(4), merged(ARM, animations=[anim(wraploop=True, controllers=[
        {'id': 3, 'type': 0, 'origin': {'c0': keys((0, 0.0), (5, 9.0))}}])])),
    'once': (base.bones(4), merged(ARM, animations=[anim(mode='once', controllers=[
        {'id': 3, 'type': 0, 'origin': {'c0': keys((0, 0.0), (5, 9.0))}}])])),
    'posed_pole': ([{k: v for k, v in b.items() if k != 'constraints'} for b in base.chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'])],
                   merged(POLE, animations=[anim(controllers=[{'id': 3, 'type': 0, 'origin': {'c0': keys((0, 0.0), (10, 4.0))}}])],
                          referencepose=[{'id': 2, 'alpha': 1.0, 'transform': base.tmat(3, -2, -20)}])),
    'posed_no_anim': ([{k: v for k, v in b.items() if k != 'constraints'} for b in base.chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'])],
                      merged(POLE, referencepose=[{'id': 1, 'alpha': 1.0, 'transform': base.tmat(10, 0, 30)}])),
    'rotated_many': (base.bones(4), {'controllers': [base.ctrl(3, 0, '50 7 3', '1.3 -0.7 2.9'), base.ctrl(3, 1, '5 9 1', '-0.4 0.25 -1.1')],
                                     'iksets': base.ik([base.chain(3, [1, 2, 3])], sub=1, root=1), 'animations': [anim()]}),
    'rules_anim': (base.with_rules(4, 3, [{'target': '1', 'mode': 'origin'}, {'target': '2', 'mode': 'origin'}]),
                   {'animations': [anim(blendrules=[{'id': 3, 'target': 2, 'animation': keys((0, 0.0), (10, 1.0))}])]}),
    'rules_plain': (base.with_rules(4, 3, [{'target': '1', 'mode': 'origin'}]), {'animations': [anim()]}),
    'rules_disabled': (base.with_rules(4, 3, [{'target': '1', 'mode': 'origin'}]),
                       {'animations': [anim(bone_tracks=[{'id': 3, 'enabled': False, 'angles': {'c2': keys((0, 0.0), (10, 0.5))}}],
                                            blendrules=[{'id': 3, 'target': 1, 'animation': keys((0, 0.2), (10, 0.9))}])]}),
    'rules_ik_target': (base.with_rules(4, 3, [{'target': '1', 'mode': 'origin'}]),
                        merged(ARM, animations=[anim(controllers=[{'id': 3, 'type': 0, 'enabled': False}],
                                                     blendrules=[{'id': 3, 'target': 1, 'animation': keys((0, 0.2), (10, 0.9))}])])),
    'rules_loop': (base.with_rules(4, 3, [{'target': '1', 'mode': 'origin'}]),
                   {'animations': [anim(wraploop=True, blendrules=[{'id': 3, 'target': 1, 'animation': keys((0, 0.2), (4, 0.9))}])]}),
    'posed_keyed_origin': ([{k: v for k, v in b.items() if k != 'constraints'} for b in base.chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'])],
                           merged(ARM, animations=[anim(bone_tracks=[{'id': 1, 'origin': {'c1': keys((0, 0.0), (10, 6.0))}}, {'id': 2, 'scale': {'c0': keys((0, 1.0), (10, 2.0))}}])],
                                  referencepose=[{'id': 1, 'alpha': 1.0, 'transform': base.tmat(4, 3, 25)}, {'id': 2, 'alpha': 1.0, 'transform': base.tmat(-2, 1, -40)}])),
    'posed_keyed_angles': ([{k: v for k, v in b.items() if k != 'constraints'} for b in base.chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'])],
                           merged(POLE, animations=[anim(wraploop=True, bone_tracks=[{'id': 1, 'angles': {'c2': keys((0, 0.2), (6, -0.4))}, 'origin': {'c0': keys((0, 1.0))}}])],
                                  referencepose=[{'id': 1, 'alpha': 1.0, 'transform': base.tmat(4, 3, 25)}, {'id': 3, 'alpha': 1.0, 'transform': base.tmat(1, -6, 70)}])),
    'posed_partial': ([{k: v for k, v in b.items() if k != 'constraints'} for b in base.chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'])],
                      merged(POLE, animations=[anim(bone_tracks=[{'id': 1, 'angles': {'c1': keys((0, 0.1), (10, 0.3))}, 'scale': {'c2': keys((0, 2.0))}},
                                                                 {'id': 3, 'origin': {'c2': keys((0, 1.0), (10, 2.0))}}])],
                             referencepose=[{'id': 1, 'alpha': 1.0, 'transform': base.tmat(4, 3, 25, 2)}, {'id': 3, 'alpha': 1.0, 'transform': base.tmat(5, -6, -70, 1)}])),
    'root_off': ([{k: v for k, v in b.items() if k != 'constraints'} for b in base.chain_bones(['10 5 0', '40 0 0', '70 10 0', '100 10 0'])],
                 merged(ARM, animations=[anim()])),
    'ctrl_only_anim': (base.bones(4), {'controllers': [base.ctrl(3, 0, '30 6 0')], 'animations': [anim()]}),
    # no bone constraints: the real compiler writes a "-nan(ind)" tail point for an empty one under Wine (stack garbage)
    'posed': ([{k: v for k, v in b.items() if k != 'constraints'} for b in base.chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'])],
              merged(ARM, animations=[anim()], referencepose=[{'id': 1, 'alpha': 1.0, 'transform': base.tmat(10, 0, 30)}])),
}


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'ik_anim_work')
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
    tex = os.path.join(work, 'materials', 'c.tex')
    if not os.path.exists(tex):
        png = os.path.join(work, 'c.png')
        base.Image.fromarray(base.np.full((64, 64, 4), 255, dtype=base.np.uint8)).save(png)
        subprocess.run([base.COMPILE, 'tex', png, tex], check=True, capture_output=True)
    only = sys.argv[2:]
    same = total = 0
    for name, (rig_bones, extra) in CASES.items():
        if only and name not in only:
            continue
        total += 1
        extra = dict(extra)
        animations = extra.pop('animations', None)
        puppet = {'texture': 'materials/c', 'material': 'c', 'bones': rig_bones, 'vertices': base.quad(),
                  'faces': [[0, 1, 2], [1, 3, 2]], 'facepriorities': [0, 0]}
        puppet.update(extra)
        doc = {'version': 'PUED0002', 'skinning': True, 'puppet': puppet}
        if animations is not None:
            doc['animations'] = animations
        src = os.path.join(work, 'models', name + '.json')
        json.dump(doc, open(src, 'w'))
        real = os.path.join(work, 'out', name + '.mdl')
        mine = os.path.join(work, 'out', name + '.mine.mdl')
        for path in (real, mine):
            if os.path.exists(path):
                os.unlink(path)
        subprocess.run([base.COMPILE, 'mdl', src, real], capture_output=True)
        result = subprocess.run([base.TOOL, 'mdl', src, mine], capture_output=True, text=True)
        if not os.path.exists(real) or not os.path.exists(mine):
            print('%-16s no output (real %s, ours %s) %s' % (name, os.path.exists(real), os.path.exists(mine), result.stderr.strip()[:120]))
            continue
        ok = open(real, 'rb').read() == open(mine, 'rb').read()
        same += ok
        print('%-16s %s' % (name, 'identical' if ok else 'DIFFERS'))
    print('%d of %d identical' % (same, total))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Puppet `controllers`, `iksets` and bone `blendrules` and `ikce` limits through the real resourcecompiler64.exe (we_compile.sh mdl) and through lwe-editor-tool: both
files have to be byte identical (editor notes 74, 75 and 76).

    compile_ik.py [work dir [case name...]]

Needs materials/c.tex in the work dir's project root (made from a 64x64 png with we_compile.sh tex when missing). Prints one line per case.
"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool')


def bones(count, branch=False):
    out = [{'id': 0, 'name': 'b0', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}]
    for i in range(1, count):
        out.append({'id': i, 'name': 'b%d' % i, 'origin': '30 %d 0' % (i * 2), 'angles': '0 0 0', 'parent': i - 1})
    if branch:
        out.append({'id': count, 'name': 'br', 'origin': '0 20 0', 'angles': '0 0 0', 'parent': 1})
    return out


def with_constraints(count, constraints):
    out = bones(count)
    out[count - 1]['constraints'] = constraints
    return out


def with_rules(count, index, rules, ids=True):
    out = bones(count)
    if not ids:
        for bone in out:
            bone.pop('id')
    out[index]['blendrules'] = rules
    return out


def chain_bones(origins, parents=None, ikce=None, index=1):
    out = [{'id': i, 'name': 'b%d' % i, 'origin': o, 'angles': '0 0 0', 'parent': (parents[i] if parents else i - 1)} for i, o in enumerate(origins)]
    out[index]['constraints'] = ikce
    return out


def ctrl(bone, kind=0, origin='60 10 0', angles='0 0 0'):
    return {'id': bone, 'type': kind, 'origin': origin, 'angles': angles}


def ik(chains, sub=0, root=0):
    return [{'bone': root, 'subbases': [{'bone': sub, 'chains': chains}]}]


def chain(end, joints):
    return {'endbone': end, 'joints': joints}


def pose(entries):
    # `puppet.referencepose`: {id, alpha, transform}, the matrix rows for row vectors (editor notes 86)
    return {'referencepose': entries}


def tmat(tx=0.0, ty=0.0, angle=0.0, tz=0.0):
    import math
    c, s = math.cos(math.radians(angle)), math.sin(math.radians(angle))
    return '%.7g %.7g 0 0 %.7g %.7g 0 0 0 0 1 0 %.7g %.7g %.7g 1' % (c, s, -s, c, tx, ty, tz)


CASES = {
    'ctrl_only': (bones(3), {'controllers': [ctrl(2)]}),
    'sub_joint': (bones(3), {'controllers': [ctrl(2)], 'iksets': ik([chain(2, [1])])}),
    'sub_no_joint': (bones(3), {'controllers': [ctrl(2)], 'iksets': ik([chain(2, [])], sub=1)}),
    'len4': (bones(4), {'controllers': [ctrl(3)], 'iksets': ik([chain(3, [1, 2])])}),
    'pole': (bones(3), {'controllers': [ctrl(2), ctrl(1, 1, '30 40 0')], 'iksets': ik([chain(2, [1])])}),
    'branch': (bones(3, True), {'controllers': [ctrl(2)], 'iksets': ik([chain(2, [1])])}),
    'two_chains': (bones(4), {'controllers': [ctrl(2), ctrl(3)], 'iksets': ik([chain(2, [1]), chain(3, [1, 2])])}),
    'empty_sub': (bones(4), {'controllers': [ctrl(3)], 'iksets': [{'bone': 0, 'subbases': []}]}),
    'empty_chains': (bones(4), {'controllers': [ctrl(3)], 'iksets': ik([])}),
    'empty_iksets': (bones(4), {'controllers': [ctrl(3)], 'iksets': []}),
    'ctrl_not_on_end': (bones(4), {'controllers': [ctrl(2)], 'iksets': ik([chain(3, [1, 2])])}),
    'rotated': (bones(4), {'controllers': [ctrl(3, 0, '50 7 3', '0.3 0.2 0.1')], 'iksets': ik([chain(3, [1, 2])])}),
    'no_ctrl': (bones(4), {'iksets': ik([chain(3, [1])])}),
    'two_sets': (bones(4), {'controllers': [ctrl(2), ctrl(3)], 'iksets': [
        {'bone': 0, 'subbases': [{'bone': 0, 'chains': [chain(2, [1])]}]},
        {'bone': 1, 'subbases': [{'bone': 1, 'chains': [chain(3, [2])]}, {'bone': 2, 'chains': [chain(3, [])]}]}]}),
    'rope': (with_constraints(4, {'ikm': 'rope'}), {'controllers': [ctrl(3)], 'iksets': ik([chain(3, [1, 2])])}),
    'rope_ikfe': (with_constraints(4, {'ikm': 'rope', 'ikfe': True}), {'controllers': [ctrl(3)], 'iksets': ik([chain(3, [1, 2])])}),
    'rope_ikse': (with_constraints(4, {'ikm': 'rope', 'ikse': True, 'ikfe': True}), {}),
    'rope_no_ctrl': (with_constraints(4, {'ikm': 'rope'}), {'iksets': ik([chain(3, [1, 2])])}),
    'ikfe_other_ikm': (with_constraints(4, {'ikm': 'spring', 'ikfe': True}), {}),
    # what the constraints window's Blend Rules tab saves (amin / amax always, the mode once the droplist was touched)
    'editor_blend': (with_rules(4, 3, [{'amin': 0, 'amax': 5, 'target': '1'}]), {}),
    'editor_blend_modes': (with_rules(5, 4, [{'amin': 0, 'amax': 5, 'target': '1', 'mode': 'origin'}, {'amin': 0, 'amax': 5, 'target': '2', 'mode': 'transform'}]), {}),
    'blend_origin': (with_rules(4, 3, [{'target': '1', 'mode': 'origin'}]), {}),
    'blend_axis': (with_rules(4, 3, [{'target': '1', 'mode': 'axis', 'amin': 0.5, 'amax': 2.0}]), {}),
    'blend_axis_chain': (with_rules(4, 3, [{'target': '1', 'mode': 'axis', 'amin': 0.5, 'amax': 2.0, 'chainalignaxis': True}]), {}),
    'blend_string_target': (with_rules(4, 3, ['1']), {}),
    'blend_two_bones': (with_rules(5, 4, [{'target': '1', 'mode': 'origin'}, {'target': '2', 'mode': 'origin'}]), {}),
    'blend_unknown_target': (with_rules(4, 3, [{'target': '9', 'mode': 'origin'}]), {}),
    'blend_numeric_target': (with_rules(4, 3, [{'target': 1, 'mode': 'origin'}]), {}),
    'blend_mode_case': (with_rules(4, 3, [{'target': '1', 'mode': 'Origin'}]), {}),
    'blend_amax_only': (with_rules(5, 1, [{'target': '2', 'mode': 'axis', 'amax': 3}]), {}),
    'blend_amin_only': (with_rules(5, 1, [{'target': '2', 'mode': 'axis', 'amin': 3}]), {}),
    'blend_amin_string': (with_rules(5, 1, [{'target': '2', 'mode': 'axis', 'amin': '1.5', 'amax': '3'}]), {}),
    'blend_no_ids': (with_rules(5, 2, [{'target': '0', 'mode': 'origin'}], ids=False), {}),
    'blend_target_float_text': (with_rules(5, 1, [{'target': '3.9', 'mode': 'origin'}]), {}),
    'ikce_left': (chain_bones(['0 0 0', '10 0 0', '10 10 0'], ikce={'ikce': True, 'ikrmin': 0.2, 'ikrmax': 0.7}), {}),
    'ikce_right': (chain_bones(['0 0 0', '10 0 0', '10 -10 0'], ikce={'ikce': True, 'ikrmin': 0.2, 'ikrmax': 0.7}), {}),
    'ikce_no_child': (chain_bones(['0 0 0', '10 0 0'], ikce={'ikce': True, 'ikrmin': 0.2, 'ikrmax': 0.7}), {}),
    'ikce_explicit_l': (chain_bones(['0 0 0', '10 0 0', '10 10 0'], ikce={'ikce': True, 'ikrmin': 0.2, 'ikrmax': 0.7, 'ikrminl': 1.0, 'ikrmaxl': 2.0}), {}),
    'ikce_min_only': (chain_bones(['0 0 0', '10 0 0', '10 10 0'], ikce={'ikce': True, 'ikrmin': 0.4}), {}),
    'ikce_false': (chain_bones(['0 0 0', '10 0 0', '10 10 0'], ikce={'ikce': False, 'ikrmin': 0.2}), {}),
    'ikce_number': (chain_bones(['0 0 0', '10 0 0', '10 10 0'], ikce={'ikce': 1, 'ikrmin': 0.2}), {}),
    'ikce_last_child': (chain_bones(['0 0 0', '10 0 0', '10 10 0', '10 -10 0'], parents=[-1, 0, 1, 1], ikce={'ikce': True, 'ikrmin': 0.2, 'ikrmax': 0.7}), {}),
    'ikce_negative': (chain_bones(['0 0 0', '10 0 0', '10 10 0'], ikce={'ikce': True, 'ikrmin': -1.0, 'ikrmax': 1.5}), {}),
    'ikce_strings': (chain_bones(['0 0 0', '10 0 0', '10 10 0'], ikce={'ikce': True, 'ikrmin': '0.2', 'ikrmax': '0.7'}), {}),
    'ikm_number': (with_constraints(4, {'ikm': 3, 'ikfe': True}), {}),
    # editor 2026-11-24: bone tails (`tp`) turn by the rotation x -> `a`; a bone without a string `a` reuses the unscaled tail
    # direction of the bone before it, so a bent chain of default bones rotates down the chain (notes 86)
    'tp_bent_default': ([dict(b, constraints={}) for b in chain_bones(['0 0 0', '100 100 0', '0 200 0', '-100 100 0'], ikce={}, index=0)], {}),
    'tp_all_empty': ([dict(b, constraints={}) for b in chain_bones(['0 0 0', '100 0 0', '100 100 0', '0 100 0'], ikce={}, index=0)], {}),
    'tp_axis_given': ([dict(b, constraints=c) for b, c in zip(chain_bones(['0 0 0', '100 0 0', '100 100 0', '0 100 0'], ikce={}, index=0), [{}, {'a': '0 1 0', 's': 50}, {'a': '1 1 0'}, {}])], {}),
    'tp_axis_zero': ([dict(b, constraints=c) for b, c in zip(chain_bones(['0 0 0', '100 0 0', '100 100 0', '0 100 0'], ikce={}, index=0), [{'a': '0 1 0'}, {'a': '0 0 0'}, {'a': ''}, {}])], {}),
    'tp_axis_back': ([dict(b, constraints=c) for b, c in zip(chain_bones(['0 0 0', '100 0 0', '100 100 0', '0 100 0'], ikce={}, index=0), [{}, {'a': '-1 0 0'}, {}, {'a': '0 -2 0'}])], {}),
    'tp_scale': ([dict(b, constraints=c) for b, c in zip(chain_bones(['0 0 0', '100 0 0', '100 100 0', '0 100 0'], ikce={}, index=0), [{'s': 7}, {'s': -3}, {'s': 0}, {'s': 2.5}])], {}),
    'tp_branch': ([dict(b, constraints={}) for b in chain_bones(['0 0 0', '30 0 0', '0 20 0', '5 5 0'], parents=[-1, 0, 0, 0], ikce={}, index=0)], {}),
    'tp_rotated': ([dict(b, constraints={}) for b in chain_bones(['0 0 0', '100 20 0', '120 150 0', '10 160 0'], ikce={}, index=0)], {}),
    'limits_axes': ([dict(b, constraints=c) for b, c in zip(chain_bones(['0 0 0', '100 0 0', '100 100 0'], ikce={}, index=0), [{'lamin': '0 0 -1.5', 'lamax': '0 0 2', 'rax': False, 'ray': False, 'raz': True}, {'lamin': '0 0 -1.5', 'lamax': '0 0 2', 'rax': True, 'ray': True, 'raz': False}, {'lamin': '0 0 0', 'lamax': '0 0 2', 'rax': True, 'ray': True, 'raz': True}])], {}),
    'limits_not_bool': ([dict(b, constraints=c) for b, c in zip(chain_bones(['0 0 0', '100 0 0'], ikce={}, index=0), [{'lamin': '0 0 -1.5', 'lamax': '0 0 2', 'rax': 1, 'ray': False, 'raz': True}, {'lamin': '1 2 3', 'lamax': '4 5 6', 'rax': True, 'ray': False, 'raz': True}])], {}),
    'pose_move_1': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), pose([{'id': 1, 'alpha': 1.0, 'transform': tmat(10, 0)}])),
    'pose_move_0': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), pose([{'id': 0, 'alpha': 1.0, 'transform': tmat(10, 0)}])),
    'pose_rot_1': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), pose([{'id': 1, 'alpha': 1.0, 'transform': tmat(0, 0, 30)}])),
    'pose_rot_move_2': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), pose([{'id': 2, 'alpha': 0.5, 'transform': tmat(3, -4, -45)}])),
    'pose_alpha_only': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), pose([{'id': 1, 'alpha': 0.5, 'transform': tmat()}])),
    'pose_two_bones': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), pose([{'id': 1, 'alpha': 1.0, 'transform': tmat(5, 0, 20)}, {'id': 3, 'alpha': 1.0, 'transform': tmat(0, 7, -10)}])),
    'pose_empty': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), pose([])),
    'pose_null': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), {'referencepose': None}),
    'pose_unknown_id': (chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), pose([{'id': 9, 'alpha': 1.0, 'transform': tmat(5, 0)}])),
    'pose_ids_permuted': ([dict(b, id=i2) for b, i2 in zip(chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1), [7, 3, 9, 4])], pose([{'id': 3, 'alpha': 1.0, 'transform': tmat(10, 0)}])),
    'pose_ids_missing': ([{k: v for k, v in b.items() if k != 'id'} for b in chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1)], pose([{'id': 0, 'alpha': 1.0, 'transform': tmat(10, 0)}])),
    'pose_with_tp': ([dict(b, constraints=c) for b, c in zip(chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=0), [{}, {'a': '0 1 0'}, {}, {'s': 12}])], pose([{'id': 1, 'alpha': 1.0, 'transform': tmat(5, 3, 40)}, {'id': 2, 'alpha': 1.0, 'transform': tmat(0, 0, -25)}])),
    'pose_rotated_bones': ([dict(b, angles='0 0 0.4') for b in chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1)], pose([{'id': 1, 'alpha': 1.0, 'transform': tmat(6, 2, 33)}])),
    'rotated_no_pose': ([dict(b, angles='0 0 0.4') for b in chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1)], {}),
    'pose_ids_missing_2': ([{k: v for k, v in b.items() if k != 'id'} for b in chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1)], pose([{'id': 2, 'alpha': 1.0, 'transform': tmat(10, 0)}])),
    'pose_ids_dup': ([dict(b, id=5) for b in chain_bones(['10 0 0', '40 0 0', '70 10 0', '100 10 0'], ikce={}, index=1)], pose([{'id': 5, 'alpha': 1.0, 'transform': tmat(10, 0)}])),
    # what the editor's chain builder writes (ObjectTemplates::addIkData): the IK keys of the window's defaults, controllers with a name
    'editor_arm': (with_constraints(4, {'preset': 'ik2limbs', 'se': False, 're': False, 'ik': True, 'ikce': False, 'ikm': '', 'ikd': 2, 'ikg': True, 'ikr': True, 'ikrd': 25, 'ikse': True, 'ikfe': False, 'm': 20.0, 'tf': 20.0}),
                   {'controllers': [{'id': 3, 'name': 'b3', 'type': 1, 'origin': '10 30 0', 'angles': '0 0 0'}, {'id': 3, 'name': '', 'type': 0, 'origin': '30 6 0', 'angles': '0 0 0'}],
                    'iksets': ik([chain(3, [1, 2, 3])], sub=1, root=1)}),
    'editor_rope': (with_constraints(4, {'preset': 'ikrope4', 'se': False, 're': False, 'ik': True, 'ikce': False, 'ikm': 'rope', 'ikd': 4, 'ge': True, 'ikg': True, 'ikr': True, 'ikrd': 25, 'ikse': True, 'ikfe': False, 'm': 600.0, 'tf': 5.0}),
                    {'controllers': [{'id': 3, 'name': 'b3', 'type': 1, 'origin': '10 30 0', 'angles': '0 0 0'}, {'id': 3, 'name': '', 'type': 0, 'origin': '30 6 0', 'angles': '0 0 0'}],
                     'iksets': ik([chain(3, [0, 1, 2, 3])])}),
    # the whole settings objects the real editor's Bone Constraints window saved (Windows VM, 2026-11-27): the compiler has to read the extra keys like ours
    'real_arm': (with_constraints(4, {'a': '1 0 0', 'gd': '6.123233995736766e-17 -1 0', 'ge': False, 'ik': True, 'ikce': False, 'ikcp': False, 'ikcpn': 1, 'ikd': 2, 'ikfe': False, 'ikg': True, 'ikm': '', 'ikr': True, 'ikrd': 25, 'ikrmax': 3.1415927, 'ikrmin': 0, 'ikse': True, 'la': False, 'lamax': '0 0 3.141592653589793', 'lamin': '0 0 -3.141592653589793', 'layout': 'simple', 'lt': False, 'ltmax': 100, 'm': 20, 'preset': 'ik2limbs', 'presetresponsiveness': 67, 'r': True, 'rax': False, 'ray': False, 'raz': True, 're': False, 'rf': 20, 'ri': 30, 'rs': 200, 's': 0, 'se': False, 't': False, 'tax': True, 'tay': True, 'taz': True, 'tf': 20, 'ti': 30, 'tm': 200, 'ts': 200}),
                 {'controllers': [{'id': 3, 'name': 'b3', 'type': 1, 'origin': '10 30 0', 'angles': '0 0 0'}, {'id': 3, 'name': '', 'type': 0, 'origin': '30 6 0', 'angles': '0 0 0'}],
                  'iksets': ik([chain(3, [1, 2, 3])], sub=1, root=1)}),
    'real_rope': (with_constraints(4, {'a': '1 0 0', 'gd': '6.123233995736766e-17 -1 0', 'ge': True, 'ik': True, 'ikce': False, 'ikcp': False, 'ikcpn': 1, 'ikd': 4, 'ikfe': False, 'ikg': False, 'ikm': 'rope', 'ikr': False, 'ikrd': 25, 'ikrmax': 3.1415927, 'ikrmin': 0, 'ikse': True, 'la': False, 'lamax': '0 0 3.141592653589793', 'lamin': '0 0 -3.141592653589793', 'layout': 'simple', 'lt': False, 'ltmax': 100, 'm': 600, 'preset': 'ikrope4', 'presetresponsiveness': 67, 'r': True, 'rax': False, 'ray': False, 'raz': True, 're': False, 'rf': 20, 'ri': 30, 'rs': 200, 's': 0, 'se': False, 't': False, 'tax': True, 'tay': True, 'taz': True, 'tf': 5, 'ti': 30, 'tm': 200, 'ts': 200}),
                  {'controllers': [{'id': 3, 'name': '', 'type': 0, 'origin': '30 6 0', 'angles': '0 0 0'}],
                   'iksets': ik([chain(3, [0, 1, 2, 3])])}),
    'real_bouncy': (with_constraints(4, {'a': '1 0 0', 'gd': '6.123233995736766e-17 -1 0', 'ge': False, 'ik': False, 'ikce': False, 'ikcp': False, 'ikcpn': 1, 'ikd': 2, 'ikfe': False, 'ikg': True, 'ikm': '', 'ikr': True, 'ikrd': 25, 'ikrmax': 3.1415927, 'ikrmin': 0, 'ikse': True, 'la': True, 'lamax': '0 0 3.141592653589793', 'lamin': '0 0 -3.141592653589793', 'layout': 'simple', 'lt': False, 'ltmax': 100, 'm': 20, 'preset': 'bouncyrotation', 'presetresponsiveness': 67, 'r': True, 'rax': False, 'ray': False, 'raz': True, 're': False, 'rf': 20, 'ri': 30, 'rs': 300, 's': 0, 'se': True, 't': False, 'tax': True, 'tay': True, 'taz': True, 'tf': 20, 'ti': 30, 'tm': 200, 'ts': 200}), {}),
    'real_gravity': (with_constraints(4, {'a': '1 0 0', 'gd': '6.123233995736766e-17 -1 0', 'ge': True, 'ik': False, 'ikce': False, 'ikcp': False, 'ikcpn': 1, 'ikd': 2, 'ikfe': False, 'ikg': True, 'ikm': '', 'ikr': True, 'ikrd': 25, 'ikrmax': 3.1415927, 'ikrmin': 0, 'ikse': True, 'la': False, 'lamax': '0 0 3.141592653589793', 'lamin': '0 0 -3.141592653589793', 'layout': 'simple', 'lt': False, 'ltmax': 100, 'm': 20, 'preset': 'gravityposition', 'presetresponsiveness': 67, 'r': False, 'rax': False, 'ray': False, 'raz': True, 're': True, 'rf': 20, 'ri': 30, 'rs': 200, 's': 0, 'se': False, 't': True, 'tax': True, 'tay': True, 'taz': True, 'tf': 20, 'ti': 30, 'tm': 200, 'ts': 200}), {}),
    # bone angles as the real editor saves them (radians "x y z", 5 decimals; Windows VM 2026-11-27: 20, 10, 30 degrees -> 0.34907 0.17453 0.52360)
    'angles': ([dict(b, angles=a) for b, a in zip(bones(4), ['0 0 0', '0.34907 0.17453 0.52360', '0.00000 -0.00000 -0.78540', '0.10000 0.20000 1.50000'])], {}),
    'angles_branch': ([dict(b, angles=a) for b, a in zip(bones(3, branch=True), ['0 0 0', '0.00000 -0.00000 0.52360', '0.00000 0.00000 -0.26180', '0.00000 0.00000 0.78540'])], {}),
    # the editor's own bone ids: a controller names its bone by id, iksets, parents and joints by the position
    'controller_ids': ([dict(b, id=[31, 22, 24, 30][i]) for i, b in enumerate(bones(4))],
                       {'controllers': [{'id': 30, 'type': 0, 'origin': '60 10 0', 'angles': '0 0 0'}, {'id': 24, 'type': 1, 'origin': '10 30 0', 'angles': '0 0 0'}],
                        'iksets': ik([chain(3, [1, 2])])}),
    # saved poses are the editor's own, the compiler passes over them
    'poses': (bones(3), {}, {'poses': [{'id': 1, 'name': 'bent', 'bones': [
        {'id': i, 'alpha': 0.5, 'transform': '2 0 0 0 0 2 0 0 0 0 1 0 5 6 0 1'} for i in range(3)]}]}),
    'tm_values': ([dict(b, constraints=c) for b, c in zip(chain_bones(['0 0 0', '100 0 0', '100 100 0', '0 100 0'], ikce={}, index=0), [{'tm': -1}, {'tm': 0}, {'tm': 55}, {'tm': 'x'}])], {}),
}


def quad(first=0, second=1):
    pts = [('0 0 0', '0 0'), ('64 0 0', '1 0'), ('0 64 0', '0 1'), ('64 64 0', '1 1')]
    return [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '%d %d %d %d' % (second, first, first, first), 'weights': '1 0 0 0'} for i, (p, u) in enumerate(pts)]


def moved(*positions):
    return [dict(v, position=p or v['position']) for v, p in zip(quad(), positions)]


# faces without area: two corners in one place, all in one place, all on a line (the vertices' normals skip them)
CASES.update({name: (chain_bones(['10 0 0', '40 0 0'], ikce={}), {'vertices': vertices}) for name, vertices in {
    'flat_pair': moved(None, None, '64 64 0', None), 'flat_first': moved('64 0 0', None, None, None),
    'flat_point': moved('0 64 0', '0 64 0', None, None), 'flat_line': moved('0 0 0', '32 32 0', '64 64 0', '96 0 0'),
    'flat_all': moved('5 5 0', '5 5 0', '5 5 0', '5 5 0'), 'flat_nearly': moved(None, None, '64 0.0001 0', None)}.items()})



# weights over turned bones: what each vertex is posed with. `cut` opens the middle column of a 3 x 3 grid
def turned(count):
    return [{'id': k, 'name': 'b%d' % k, 'parent': k - 1, 'origin': '%d %d 0' % (7 + 21 * k, 11 + 9 * k), 'angles': '0 0 %g' % (0, .5, -1.2)[k % 3]} for k in range(count)]


def grid(cut):
    vertices, faces = [], []
    for k in range(9):
        x, y = k % 3, k // 3
        vertices.append({'id': k + 1, 'position': '%g %g 0' % (x * 23.3333, y * 19.7), 'offset': '0 0 0', 'uvs': '%g %g' % (x / 2, y / 2),
                         'indices': ('0 1 0 0', '1 2 0 0', '2 1 0 0')[x], 'weights': ('0.7 0.3 0 0', '0.6 0.4 0 0', '1 0 0 0')[(x + y) % 3]})
        if x < 2 and y < 2:
            faces += [[k, k + 1, k + 4], [k, k + 4, k + 3]]
    if cut:
        for k, beside, copy in ((1, [5, 1], 10), (4, [2, 8], 11), (7, [5, 7], 12)):
            vertices[k].update(adjacentvertexids=beside, duplicatedvertices=[copy])
    extra = {'vertices': vertices, 'faces': faces, 'facepriorities': [0] * len(faces)}
    return {**extra, 'spliceedges': [1, 2]} if cut else extra


CASES.update({'turned_grid': (turned(3), grid(False)), 'turned_unskinned': (turned(3), grid(False), {'skinning': False}),
              'turned_cut': (turned(3), grid(True)), 'turned_cut_four': (turned(4), grid(True))})


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'ik_work')
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(work, sub), exist_ok=True)
    tex = os.path.join(work, 'materials', 'c.tex')
    if not os.path.exists(tex):
        png = os.path.join(work, 'c.png')
        Image.fromarray(np.full((64, 64, 4), 255, dtype=np.uint8)).save(png)
        subprocess.run([COMPILE, 'tex', png, tex], check=True, capture_output=True)
    only = sys.argv[2:]
    names = [n for n in CASES if not only or n in only]

    def run(name):
        rig_bones, extra, *beside = CASES[name]
        ids = [rig_bones[k].get('id', k) for k in (0, 1)] if name == 'controller_ids' else (0, 1)
        puppet = {'texture': 'materials/c', 'material': 'c', 'bones': rig_bones, 'vertices': quad(*ids), 'faces': [[0, 1, 2], [1, 3, 2]], 'facepriorities': [0, 0]}
        puppet.update(extra)
        src = os.path.join(work, 'models', name + '.json')
        real = os.path.join(work, 'out', name + '.mdl')
        mine = os.path.join(work, 'out', name + '.mine.mdl')
        json.dump({'version': 'PUED0003', 'skinning': True, 'puppet': puppet, **(beside[0] if beside else {})}, open(src, 'w'))
        for path in (real, mine):
            if os.path.exists(path):
                os.unlink(path)
        subprocess.run([COMPILE, 'mdl', src, real], capture_output=True)
        subprocess.run([TOOL, 'mdl', src, mine], capture_output=True)
        if not os.path.exists(real) or not os.path.exists(mine):
            return 'no output (real %s, ours %s)' % (os.path.exists(real), os.path.exists(mine))
        return 'identical' if open(real, 'rb').read() == open(mine, 'rb').read() else 'DIFFERS'

    same = 0
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        for name, result in zip(names, pool.map(run, names)):
            same += result == 'identical'
            print('%-16s %s' % (name, result), flush=True)
    print('%d of %d identical' % (same, len(names)))


if __name__ == '__main__':
    main()

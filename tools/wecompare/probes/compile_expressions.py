#!/usr/bin/env python3
"""Puppet expressions (`puppet.expressions` with a matrix of blend shapes, `expressionchannels` of a clip) and the bone settings of
blend shapes through the real resourcecompiler64.exe and lwe-editor-tool: both files have to be byte identical.

    compile_expressions.py [work dir [case name...]]
    compile_expressions.py --fixtures <work dir> <case name>...     the unit test's ExpressionFixtures.h (real compiler's hashes)

The compiler turns the value of an expression into weights of its blend shapes per frame, the engine never sees the expression.
"""
import os
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compile_appearances as base  # noqa: E402


def shape(ident, vertices, offset='3 1 0', alpha=1.0, **more):
    return dict({'id': ident, 'name': 'shape%d' % ident, 'scriptaccess': False,
                 'vertices': [{'id': v, 'offset': offset, 'alpha': alpha} for v in vertices]}, **more)


SHAPES = [shape(1, (1, 2)), shape(2, (2, 3, 10), '-4 2 1'), shape(3, (5, 11), '0 -6 0', 0.5)]


def expression(cells, ident=7, **more):
    return dict({'id': ident, 'name': 'mood', 'defaultlabel': 'Expression 1', 'dimensions': 1, 'xmin': 0, 'xmax': 2, 'ymin': 0, 'ymax': 1,
                 'blendshapematrix': [{'x': x, 'y': y, 'blendshapes': shown} for (x, y), shown in cells.items()]}, **more)


def key(frame, value, smooth=False):
    if not smooth:
        return {'frame': frame, 'value': value, 'back': {'enabled': False, 'x': 0, 'y': 0}, 'front': {'enabled': False, 'x': 0, 'y': 0}}
    return {'frame': frame, 'value': value, 'back': {'enabled': True, 'x': -2, 'y': 0}, 'front': {'enabled': True, 'x': 2, 'y': 0}}


def clip(channels, length=8, mode='loop', wrap=False, ident=1):
    return {'id': ident, 'name': 'talk%d' % ident, 'mode': mode, 'wraploop': wrap, 'fps': 10, 'length': length, 'bones': [],
            'expressionchannels': [{'id': i, 'animation': keys} for i, keys in channels.items()]}


def puppet(expressions, clips=None, shapes=None, **more):
    return base.locked([], clips, blendshapes=shapes or SHAPES, expressions=expressions, **more)


RAMP = [key(0, 0), key(8, 2)]
TWO = {(0, 0): {'1': 1.0}, (1, 0): {'2': 0.8, '3': 0.4}, (2, 0): {'3': 1.5}}
FADE = {'modifierbone': '2', 'modifiermode': 'point', 'modifierstartdistance': 40, 'modifierenddistance': 10.5}

CASES = {
    'unused': lambda: puppet([expression({(1, 0): {'2': 1.0}})]),
    'small_weight': lambda: puppet([expression({(1, 0): {'1': 0.001, '2': 0.0011}})]),
    'ramp': lambda: puppet([expression(TWO)], [clip({7: RAMP})]),
    'smooth': lambda: puppet([expression(TWO)], [clip({7: [key(0, 0, True), key(4, 2, True), key(8, 0.3, True)]})]),
    'wrap': lambda: puppet([expression(TWO)], [clip({7: RAMP}, wrap=True)]),
    'single': lambda: puppet([expression(TWO)], [clip({7: RAMP}, mode='single')]),
    'negative': lambda: puppet([expression({(-1, 0): {'1': 1.0}, (0, 0): {'2': 1.0}, (1, 0): {'3': 1.0}}, xmin=-1)],
                               [clip({7: [key(0, -1), key(8, 1)]})]),
    'rows': lambda: puppet([expression({(0, 0): {'1': 0.5}, (0, 1): {'1': 0.9}, (1, 1): {'2': 1.0}}, dimensions=2)], [clip({7: RAMP})]),
    'shared': lambda: puppet([expression(TWO), expression({(1, 0): {'1': 1.0}}, 9)], [clip({7: RAMP, 9: [key(0, 1), key(8, 0)]})]),
    'no_keys': lambda: puppet([expression(TWO)], [clip({7: []})]),
    'never_shown': lambda: puppet([expression({(2, 0): {'1': 1.0}})], [clip({7: [key(0, 0.5)]})]),
    'unknown_id': lambda: puppet([expression(TWO)], [clip({8: RAMP})]),
    'two_clips': lambda: puppet([expression(TWO)], [clip({7: RAMP}), clip({}, ident=2), clip({7: [key(2, 1)]}, 4, ident=3)]),
    'same_cell': lambda: puppet([dict(expression({(0, 0): {'1': 0.5}}), blendshapematrix=[
        {'x': 0, 'y': 0, 'blendshapes': {'1': 0.5, '2': 1}}, {'x': 0, 'y': 0, 'blendshapes': {'1': 0.25}}])], [clip({7: RAMP})]),
    'with_script': lambda: puppet([expression({(1, 0): {'2': 1.0}})], [clip({7: RAMP})],
                                  [dict(SHAPES[0], scriptaccess=True), SHAPES[1], SHAPES[2]]),
    'shadow': lambda: puppet([expression(TWO)], [clip({7: RAMP})], virtualshadowgeometry=True),
    'tiny': lambda: puppet([expression({(0, 0): {'1': 1.0}})], [clip({7: RAMP})], [shape(1, (1, 2), '0.2 0.1 0')]),
    'zero_neighbour': lambda: puppet([expression({(0, 0): {'1': 1.0}})], [clip({7: RAMP})], [shape(1, (1, 2)), shape(2, (2, 5), '0 0 0')]),
    'all_zero': lambda: puppet([expression({(0, 0): {'1': 1.0}})], [clip({7: RAMP})], [shape(1, (1, 2), '0 0 0')]),
    'fade_point': lambda: puppet([expression(TWO)], [clip({7: RAMP})], [dict(SHAPES[0], settings=FADE), SHAPES[1], SHAPES[2]]),
    'fade_axis': lambda: puppet([expression(TWO)], None, [SHAPES[0], dict(SHAPES[1], settings=dict(FADE, modifiermode='axis'))]),
    'fade_defaults': lambda: puppet([expression(TWO)], None, [dict(SHAPES[0], settings={'modifierbone': '1'}), SHAPES[1]]),
    'fade_none': lambda: puppet([expression(TWO)], None, [dict(SHAPES[0], settings=dict(FADE, modifierbone='')), SHAPES[1]]),
    'fade_gone': lambda: puppet([expression(TWO)], None, [dict(SHAPES[0], settings=dict(FADE, modifierbone='77')), SHAPES[1]]),
}


def main():
    base.CASES = CASES
    if sys.argv[1:2] == ['--fixtures']:
        return base.fixtures(sys.argv[2], sys.argv[3:])
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'expression_work')
    png = base.prepare(work)
    names = [n for n in CASES if len(sys.argv) < 3 or n in sys.argv[2:]]
    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda name: base.run(work, png, name), names))
    for name, _, text in results:
        print('%-18s %s' % (name, text))
    print('%d of %d match' % (sum(ok for _, ok, _ in results), len(results)))


if __name__ == '__main__':
    main()

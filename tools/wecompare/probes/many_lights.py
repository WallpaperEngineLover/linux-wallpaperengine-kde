#!/usr/bin/env python3
"""More than 32 point lights (WE 2.9's cluster path takes 256): light_types.py's lit sheet under a grid of small coloured
lpoint lights, numbered so a cut list shows as missing spots at the end of the grid.

    many_lights.py make <outdir> <count>
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import light_types  # noqa: E402


def make(out, count):
    light_types.make(out, 'lpoint')
    scene = json.load(open(out + '/scene.json'))
    scene['objects'] = [o for o in scene['objects'] if o.get('name') != 'l1']
    columns = 10
    for i in range(count):
        x = 150 + (i % columns) * 180
        y = 120 + (i // columns) * 160
        hue = [(1, 0.3, 0.3), (0.3, 1, 0.3), (0.3, 0.3, 1)][i % 3]
        scene['objects'].append({'id': 200 + i, 'name': 'l%d' % i, 'light': 'lpoint', 'origin': '%d %d 120' % (x, y),
                                 'radius': 260.0, 'intensity': 10.0, 'color': '%g %g %g' % hue, 'visible': True})
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(os.path.abspath(sys.argv[2]), int(sys.argv[3]))
    else:
        sys.exit(__doc__)

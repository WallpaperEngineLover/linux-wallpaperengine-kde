#!/usr/bin/env python3
"""WE 2.9 SSAO occluders: a solid sprite (billboard4 SPRITE, blending normal) in front of generic4_reflection.py's car,
so the AO the sprite adds around itself on the lit car shows.

    sprite_ssao.py make <outdir>

Capture with the rig's ssao at ultra and disabled (compare the AO of this scene with the car scene's own: their
difference outside the sprite is what the sprite occludes); render ours with OURS_ARGS="--ssao ultra".
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import generic4_reflection  # noqa: E402
import sprite_layer  # noqa: E402


def make(out):
    out = os.path.abspath(out)
    generic4_reflection.make(out, "-4.25 1.5 2.0", "-4.25 0.6 -1.9", 60.0)
    sprite_layer.compile_assets(out)
    json.dump({'passes': [{'blending': 'normal', 'cullmode': 'nocull', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                           'shader': 'billboard4', 'combos': {'SPRITE': 1, 'LIGHTING': 0}, 'textures': ['sprites/spr']}]},
              open(out + '/materials/sprites/spr_solid.json', 'w'))
    scene = json.load(open(out + '/scene.json'))
    scene['objects'].append({'id': 400, 'name': 'sprite', 'sprite': 'materials/sprites/spr_solid.json',
                             'origin': '-4.25 0.95 -1.1', 'angles': '0 0 0', 'scale': '1 1 1', 'size': 0.25,
                             'occlusion': False, 'visible': True})
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        sys.exit(__doc__)

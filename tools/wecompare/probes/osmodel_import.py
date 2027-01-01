#!/usr/bin/env python3
"""The editor's .osmodel import (lwe-editor-tool add-model3d, WE 2.9's Import Model) as a test project for live WE.

    osmodel_import.py <outdir>     <outdir>/src: osmodel.py's billboard case with two textured materials and a
                                   tree.features.json; <outdir>/proj: a new 3D project with the import, the camera
                                   moved back to see the 50 unit quads

Render with WE_INSTALL=we29 render_we.py <outdir>/proj (take the second frame, the first can be WE's start window)
and LWE_WORKSHOP_DIR=<outdir> render_ours.sh <dir> proj. 2026-12-17: identical (mean difference 0.0): the wall is
additive from its texture's light_blending, the billboard is billboard4 + RECEIVESHADOWS 0 and nocull from
featureMaterial "leafy".
"""
import json
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import osmodel  # noqa: E402

TOOL = os.environ.get('LWE_EDITOR_TOOL', os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool'))


def main(out):
    out = os.path.abspath(out)
    for folder in ('src', 'proj'):
        shutil.rmtree(os.path.join(out, folder), ignore_errors=True)
    os.makedirs(out + '/src')
    nodes, meshes, sets, animations = osmodel.CASES['billboard']()
    materials = [{'name': 'Wall', 'albedoTexture': 'wall.png'},
                 {'name': 'Leaf', 'featureMaterial': 'leafy', 'albedoTexture': 'leaf.png'}]
    osmodel.write(out + '/src/tree.osmodel', nodes, meshes, sets, animations, materials)
    Image.fromarray(np.full((8, 8, 4), (230, 40, 40, 255), dtype=np.uint8)).save(out + '/src/wall.png')
    Image.fromarray(np.full((8, 8, 4), (40, 200, 40, 255), dtype=np.uint8)).save(out + '/src/leaf.png')
    json.dump({'schema': 'raymap.engine_features.v1',
               'materials': [{'obj_material': 'leafy', 'required_features': ['two_sided_geometry']},
                             {'base_texture': {'exported_png': 'wall.png'}, 'required_features': ['light_blending']}]},
              open(out + '/src/tree.features.json', 'w'))
    subprocess.run([TOOL, 'new3d', out + '/proj', 'osmodel import'], check=True)
    subprocess.run([TOOL, 'add-model3d', out + '/proj', out + '/src/tree.osmodel'], check=True)
    scene = json.load(open(out + '/proj/scene.json'))
    scene['camera'] = {'center': '0 0 0', 'eye': '0 0 300', 'up': '0 1 0'}
    scene['objects'][0]['angles'] = '0 1.0472 0'
    scene['general']['clearcolor'] = '0.1 0.1 0.1'
    json.dump(scene, open(out + '/proj/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])

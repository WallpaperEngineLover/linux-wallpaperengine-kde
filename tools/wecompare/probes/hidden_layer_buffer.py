#!/usr/bin/env python3
"""What a hidden image layer leaves in _rt_imageLayerComposite_<id>_a, which another layer draws.

    hidden_layer_buffer.py make <outdir> <plain|effect> <alpha>

A hidden orange picture (alpha ramp 0..1 from left to right, object alpha <alpha>), alone or with a still scroll effect,
read by two visible layers: translucent on the left, blending "normal" on the right (shows the buffer's plain colour).
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def make(out, case, alpha):
    for folder in ('materials', 'models'):
        os.makedirs(out + '/' + folder, exist_ok=True)
    work = tempfile.mkdtemp()
    try:
        im = Image.new('RGBA', (256, 256))
        im.putdata([(255, 140, 20, x) for _ in range(256) for x in range(256)])
        im.save(work + '/ramp.png')
        json.dump({'format': 'rgba8888', 'nomip': True}, open(work + '/ramp.tex-json', 'w'))
        subprocess.run([os.path.join(HERE, '..', 'wine', 'we_compile.sh'), 'tex', work + '/ramp.png',
                        out + '/materials/ramp.tex', work + '/ramp.tex-json'], check=True, capture_output=True)
    finally:
        shutil.rmtree(work)
    for name, texture, blending in (('ramp', 'ramp', 'translucent'), ('over', '_rt_imageLayerComposite_1_a', 'translucent'),
                                    ('raw', '_rt_imageLayerComposite_1_a', 'normal')):
        json.dump({'passes': [{'shader': 'genericimage2', 'textures': [texture], 'blending': blending}]},
                  open(out + '/materials/%s.json' % name, 'w'))
        json.dump({'material': 'materials/%s.json' % name, 'width': 256, 'height': 256},
                  open(out + '/models/%s.json' % name, 'w'))
    effects = []
    if case == 'effect':
        effects = [{'file': 'effects/scroll/effect.json', 'id': 5, 'name': '', 'visible': True,
                    'passes': [{'id': 6, 'constantshadervalues': {'speedx': 0, 'speedy': 0, 'repeat': '1 1'}}]}]
        for folder in ('materials', 'shaders'):
            shutil.copytree(ASSETS + '/effects/scroll/' + folder, out + '/' + folder, dirs_exist_ok=True)
    objects = [{'id': 1, 'name': 'hidden', 'image': 'models/ramp.json', 'origin': '300 900 0', 'size': '256 256',
                'visible': False, 'alpha': alpha, 'effects': effects}]
    for i, (name, x) in enumerate((('over', 600), ('raw', 1300))):
        objects.append({'id': 2 + i, 'name': name, 'image': 'models/%s.json' % name, 'origin': '%d 540 0' % x,
                        'size': '512 512', 'visible': True, 'dependencies': [1]})
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'hidden layer buffer', 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    json.dump({'version': 3, 'camera': {'center': '0 0 -1', 'eye': '0 0 0', 'up': '0 1 0'},
               'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0.2 0.2 0.6',
                           'bloom': False, 'cameraparallax': False}, 'objects': objects},
              open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 5 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3], float(sys.argv[4]))
    else:
        sys.exit(__doc__)

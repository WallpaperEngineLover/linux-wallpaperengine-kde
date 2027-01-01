#!/usr/bin/env python3
"""WE 2.9 per axis texture address modes.

    uv_address.py make <outdir> layer <none|u|v|all>
    uv_address.py make <outdir> tex <default|clampu|clampv|mirroru|mirrorv|mirroruv>

`layer`: an image layer with the transform effect zoomed out (scale 1.6, its own CLAMP combo off), so the layer's
buffer is sampled outside 0..1; the object has clampuvs false plus clampu / clampv (`all` = clampuvs true).
`tex`: a cube whose UVs run from -0.5 to 1.5, unlit generic4, texture compiled by the real resourcecompiler64 with that
texture json option (flags 0x80 / 0x100 / 0x200 / 0x400).
The picture is the same coded image in both: a red left half with a white stripe at the top, a blue right half.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')


def picture(path):
    from PIL import Image, ImageDraw
    im = Image.new('RGBA', (256, 256), (0, 0, 255, 255))
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, 127, 255), fill=(255, 0, 0, 255))
    d.rectangle((0, 0, 255, 40), fill=(255, 255, 255, 255))
    d.rectangle((200, 200, 255, 255), fill=(0, 255, 0, 255))
    im.save(path)


def texture(out, name, options):
    os.makedirs(out + '/materials', exist_ok=True)
    work = tempfile.mkdtemp()
    try:
        png = work + '/' + name + '.png'
        picture(png)
        json.dump(dict({'format': 'rgba8888', 'nomip': True}, **options), open(work + '/' + name + '.tex-json', 'w'))
        subprocess.run([COMPILE, 'tex', png, out + '/materials/' + name + '.tex', work + '/' + name + '.tex-json'],
                       check=True, capture_output=True)
    finally:
        shutil.rmtree(work)


def project(out, title):
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': title, 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))


def make_layer(out, case):
    texture(out, 'pic', {})
    json.dump({'passes': [{'shader': 'genericimage2', 'textures': ['pic'], 'blending': 'translucent'}]},
              open(out + '/materials/pic.json', 'w'))
    os.makedirs(out + '/models', exist_ok=True)
    json.dump({'material': 'materials/pic.json', 'width': 512, 'height': 512}, open(out + '/models/pic.json', 'w'))
    layer = {'id': 1, 'name': 'pic', 'image': 'models/pic.json', 'origin': '960 540 0', 'size': '512 512',
             'visible': True, 'clampuvs': case == 'all',
             'effects': [{'file': 'effects/transform/effect.json', 'id': 2, 'name': 'transform', 'visible': True,
                          'passes': [{'id': 3, 'combos': {'CLAMP': 0, 'MODE': 0},
                                      'constantshadervalues': {'scale': '1.6 1.6', 'offset': '0 0'}}]}]}
    if case == 'u':
        layer['clampu'] = True
    if case == 'v':
        layer['clampv'] = True
    json.dump({'version': 3, 'camera': {'center': '960 540 0', 'eye': '960 540 1', 'up': '0 1 0'},
               'general': {'orthogonalprojection': {'width': 1920, 'height': 1080}, 'clearcolor': '0.2 0.2 0.2',
                           'bloom': False, 'cameraparallax': False},
               'objects': [layer]}, open(out + '/scene.json', 'w'), indent=1)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    for folder in ('materials', 'shaders'):
        shutil.copytree(assets + '/effects/transform/' + folder, out + '/' + folder, dirs_exist_ok=True)
    project(out, 'uv address layer')


def make_tex(out, case):
    import compile_obj
    options = {'default': {}, 'clampu': {'clampu': True}, 'clampv': {'clampv': True}, 'mirroru': {'mirroru': True},
               'mirrorv': {'mirrorv': True}, 'mirroruv': {'mirroru': True, 'mirrorv': True}}[case]
    texture(out, 'pic', options)
    os.makedirs(out + '/models/q', exist_ok=True)
    os.makedirs(out + '/materials/models/q', exist_ok=True)
    work = tempfile.mkdtemp()
    try:
        folder = work + '/models/q'
        os.makedirs(folder)
        os.makedirs(work + '/materials')
        obj = compile_obj.cube().replace('vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1', 'vt -0.5 -0.5\nvt 1.5 -0.5\nvt 1.5 1.5\nvt -0.5 1.5')
        open(folder + '/q.obj', 'w').write(obj)
        open(folder + '/q.json', 'w').write('{"normals": true, "tangentspace": true}')
        open(folder + '/cube.mtl', 'w').write('newmtl red\nKd 1 1 1\n')
        subprocess.run([COMPILE, 'mdl', folder + '/q.obj', out + '/models/q/q.mdl'], check=True, capture_output=True)
    finally:
        shutil.rmtree(work)
    json.dump({'passes': [{'blending': 'normal', 'cullmode': 'normal', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                           'shader': 'generic4', 'combos': {'LIGHTING': 0}, 'constantshadervalues': {},
                           'textures': ['pic']}]}, open(out + '/materials/models/q/red.json', 'w'), indent=1)
    json.dump({'version': 3, 'camera': {'center': '0 0 0', 'eye': '0 0 4', 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': 50.0, 'nearz': 0.01, 'farz': 1000.0,
                           'clearcolor': '0.2 0.2 0.2', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '1 1 1', 'skylightcolor': '1 1 1'},
               'objects': [{'id': 1, 'name': 'cube', 'model': 'models/q/q.mdl', 'origin': '0 0 0',
                            'angles': '0 0 0', 'scale': '1 1 1', 'visible': True}]},
              open(out + '/scene.json', 'w'), indent=1)
    project(out, 'uv address tex')


if __name__ == '__main__':
    a = sys.argv
    if len(a) == 5 and a[1] == 'make' and a[3] == 'layer':
        make_layer(a[2], a[4])
    elif len(a) == 5 and a[1] == 'make' and a[3] == 'tex':
        make_tex(a[2], a[4])
    else:
        sys.exit(__doc__)

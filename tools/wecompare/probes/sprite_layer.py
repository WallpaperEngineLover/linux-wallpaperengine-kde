#!/usr/bin/env python3
"""WE 2.9 sprite layers (object key "sprite" = a billboard4 SPRITE material) in a perspective scene.

    sprite_layer.py make <outdir> <case>      cases: sprite_layer.py list

Every scene has an opaque cube at the origin (compiled by the real resourcecompiler64) and one sprite object whose keys
come from the case. The sprite texture is 256 x 128 (aspect 0.5): red left half, blue right half, a white stripe at the
top and a green corner at the bottom right, so orientation, roll, pivot and aspect all show.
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

CASES = {
    'facing': {'origin': '-1.5 1.5 0'},
    'nocclusion': {'origin': '-1.5 1.5 0', 'occlusion': False},
    'size': {'origin': '-1.5 1.5 0', 'size': 2.0, 'occlusion': False},
    'scale': {'origin': '-1.5 1.5 0', 'scale': '2 0.5 1', 'occlusion': False},
    'pivot': {'origin': '-1.5 1.5 0', 'pivot': '0 1', 'occlusion': False},
    'rotation': {'origin': '-1.5 1.5 0', 'rotation': 0.6, 'occlusion': False},
    'color': {'origin': '-1.5 1.5 0', 'color': '1 0.5 0.25', 'alpha': 0.5, 'occlusion': False},
    'axis': {'origin': '-1.5 1.5 0', 'orientation': 1, 'axis': '0.3 1 0.2', 'occlusion': False},
    'axisobject': {'origin': '-1.5 1.5 0', 'orientation': 1, 'axis': '0 1 0', 'worldspace': False,
                   'angles': '0 0 0.7', 'occlusion': False},
    'direction': {'origin': '-1.5 1.5 0', 'orientation': 2, 'axis': '0.4 -0.2 -1', 'occlusion': False},
    'directionobject': {'origin': '-1.5 1.5 0', 'orientation': 2, 'axis': '0 0 -1', 'worldspace': False,
                        'angles': '0.5 0.4 0', 'occlusion': False},
    'screencenter': {'origin': '-1.5 1.5 0', 'orienttowardsscreencenter': True, 'occlusion': False},
    'behind': {'origin': '0.3 0.2 -1.8'},
    'halfbehind': {'origin': '1.0 0.4 -1.8'},
    'testscale': {'origin': '1.0 0.4 -1.8', 'occlusiontestscale': 6.0},
    'camerarelative': {'origin': '0 0 -20', 'camerarelative': True, 'size': 3.0},
    'rotation30': {'origin': '-1.5 1.5 0', 'rotation': 30, 'occlusion': False},
}
for step in range(7):
    CASES['edge%d' % step] = {'origin': '%g 0.3 -2.5' % (0.8 + 0.2 * step), 'occlusiontestscale': 4.0, 'size': 1.5}


def picture(path):
    from PIL import Image, ImageDraw
    im = Image.new('RGBA', (256, 128), (0, 0, 255, 255))
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, 127, 127), fill=(255, 0, 0, 255))
    d.rectangle((0, 0, 255, 24), fill=(255, 255, 255, 255))
    d.rectangle((200, 90, 255, 127), fill=(0, 255, 0, 255))
    im.save(path)


def compile_assets(out):
    import compile_obj
    work = tempfile.mkdtemp()
    try:
        os.makedirs(out + '/materials/sprites', exist_ok=True)
        png = work + '/spr.png'
        picture(png)
        json.dump({'format': 'rgba8888', 'nomip': True}, open(work + '/spr.tex-json', 'w'))
        subprocess.run([COMPILE, 'tex', png, out + '/materials/sprites/spr.tex', work + '/spr.tex-json'], check=True,
                       capture_output=True)
        folder = work + '/models/box'
        os.makedirs(folder)
        os.makedirs(work + '/materials')
        open(folder + '/box.obj', 'w').write(compile_obj.cube())
        open(folder + '/box.json', 'w').write('{"normals": true, "tangentspace": true}')
        open(folder + '/cube.mtl', 'w').write('newmtl red\nKd 1 1 1\n')
        os.makedirs(out + '/models/box', exist_ok=True)
        subprocess.run([COMPILE, 'mdl', folder + '/box.obj', out + '/models/box/box.mdl'], check=True, capture_output=True)
    finally:
        shutil.rmtree(work)


def make(out, case):
    compile_assets(out)
    os.makedirs(out + '/materials/models/box', exist_ok=True)
    json.dump({'passes': [{'blending': 'normal', 'cullmode': 'normal', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                           'shader': 'generic4', 'combos': {'LIGHTING': 0}, 'constantshadervalues': {'color': '0.5 0.5 0.5'},
                           'textures': ['util/white']}]}, open(out + '/materials/models/box/red.json', 'w'), indent=1)
    json.dump({'passes': [{'blending': 'translucent', 'cullmode': 'nocull', 'depthtest': 'enabled', 'depthwrite': 'disabled',
                           'shader': 'billboard4', 'combos': {'SPRITE': 1, 'LIGHTING': 0},
                           'textures': ['sprites/spr']}]}, open(out + '/materials/sprites/spr_sprite.json', 'w'), indent=1)
    sprite = {'id': 2, 'name': 'sprite', 'sprite': 'materials/sprites/spr_sprite.json', 'origin': '0 0 0',
              'angles': '0 0 0', 'scale': '1 1 1', 'visible': True}
    sprite.update(CASES[case])
    objects = [
        {'id': 1, 'name': 'box', 'model': 'models/box/box.mdl', 'origin': '0 0 0', 'angles': '0 0.5 0',
         'scale': '1 1 1', 'visible': True},
        sprite,
    ]
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'sprite ' + case, 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    json.dump({'version': 3, 'camera': {'center': '0 0 0', 'eye': '1.5 2 6', 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': 50.0, 'nearz': 0.01, 'farz': 1000.0,
                           'clearcolor': '0.15 0.15 0.15', 'bloom': False, 'cameraparallax': False,
                           'ambientcolor': '1 1 1', 'skylightcolor': '1 1 1'},
               'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    a = sys.argv
    if len(a) == 2 and a[1] == 'list':
        print(' '.join(CASES))
    elif len(a) == 4 and a[1] == 'make':
        make(a[2], a[3])
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
"""Where the cursor hits a 3D model whose bounds are not around its origin (box from x 1 to 5): WE 2.9 tests the bounds where they are,
2.8 a box of their size starting at the origin. Live WE 2.9 and this engine.

    cursor_model.py make <outdir>
    cursor_model.py plan we|ours          the pointer plan: `wine/we_cursor.sh`'s argument (WE_INSTALL=we29), or ours'
                                          LWE_HEADLESS_CURSOR_PATH

The model's script writes the number of clicks and the last local position into the text. Clicks: left of the model where 2.8's box is, the
model's right end, empty space.
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
LOW, HIGH = (1, 0, 0), (5, 1, 1)
CORNERS = [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1)]
FACES = [(1, 4, 3, 2), (5, 6, 7, 8), (1, 2, 6, 5), (2, 3, 7, 6), (3, 4, 8, 7), (5, 8, 4, 1)]
EYE, FOV = 12.0, 50.0
CLICKS = [(0.4, 0.5), (4.6, 0.3), (2.0, -2.0)]
SCRIPT = """'use strict';
let count = 0;
export function update(value) { return value; }
export function cursorClick(e) {
  count++;
  const l = e.localPosition;
  thisScene.getLayer('line').text = 'n=' + count + ' ' + [l.x, l.y, l.z].map(v => v.toFixed(2)).join(' ');
}
"""


def make(out):
    out = os.path.abspath(out)
    work = out + '/.compile'
    for folder in (out + '/models', out + '/materials', out + '/fonts', work + '/models/box', work + '/materials'):
        os.makedirs(folder, exist_ok=True)
    shutil.copy(ASSETS + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    points = [tuple(LOW[a] + c[a] * (HIGH[a] - LOW[a]) for a in range(3)) for c in CORNERS]
    with open(work + '/models/box/box.obj', 'w') as target:
        target.write('mtllib box.mtl\no box\nusemtl red\nvt 0 0\nvn 0 0 1\n')
        target.writelines('v %g %g %g\n' % p for p in points)
        target.writelines('f ' + ' '.join('%d/1/1' % i for i in face) + '\n' for face in FACES)
    open(work + '/models/box/box.mtl', 'w').write('newmtl red\nKd 0.8 0.2 0.2\n')
    json.dump({'normals': True}, open(work + '/models/box/box.json', 'w'))
    done = subprocess.run([os.path.join(HERE, '..', 'wine', 'we_compile.sh'), 'mdl', work + '/models/box/box.obj', out + '/models/box.mdl'],
                          capture_output=True, text=True)
    if not os.path.exists(out + '/models/box.mdl'):
        sys.exit(done.stdout[-600:] + done.stderr[-600:])
    shutil.rmtree(work)
    data = open(out + '/models/box.mdl', 'rb').read()
    material = data[data.index(b'materials/'):].split(b'\0')[0].decode()
    os.makedirs(os.path.dirname(out + '/' + material), exist_ok=True)
    json.dump({'passes': [{'shader': 'flat', 'blending': 'normal', 'cullmode': 'nocull', 'depthtest': 'enabled', 'depthwrite': 'enabled',
                           'constantshadervalues': {'color': '0.8 0.2 0.2'}}]}, open(out + '/' + material, 'w'))
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': 'cursor model', 'general': {'properties': {}}}, open(out + '/project.json', 'w'))
    objects = [{'id': 10, 'name': 'box', 'model': 'models/box.mdl', 'origin': '0 0 0', 'angles': '0 0 0', 'scale': '1 1 1',
                'visible': {'script': SCRIPT, 'scriptproperties': {}, 'value': True}},
               {'id': 20, 'name': 'line', 'text': 'n=0', 'font': 'fonts/mono.ttf', 'pointsize': 16, 'origin': '-5 3 0', 'scale': '0.01 0.01 0.01',
                'color': '1 1 1', 'horizontalalign': 'left', 'visible': True}]
    json.dump({'version': 3, 'camera': {'center': '0 0 0', 'eye': '0 0 %g' % EYE, 'up': '0 1 0'},
               'general': {'orthogonalprojection': None, 'fov': FOV, 'nearz': 0.1, 'farz': 100.0, 'clearcolor': '0 0 0.2', 'bloom': False,
                           'cameraparallax': False}, 'objects': objects}, open(out + '/scene.json', 'w'), indent=1)


def plan(kind):
    import math
    steps = []
    for n, (x, y) in enumerate(CLICKS):
        reach = math.tan(math.radians(FOV / 2)) * (EYE - HIGH[2])
        fx, fy = 0.5 + x / (2 * reach * 1920 / 1058), 0.5 + y / (2 * reach)
        steps.append('%d,%d,c' % (round(4 + fx * 1920), round(30 + (1 - fy) * 1058)) if kind == 'we' else
                     '%.1f:%.5f,%.5f,d;%.1f:%.5f,%.5f' % (1 + n, fx, fy, 1.3 + n, fx, fy))
    return (' ' if kind == 'we' else ';').join(steps)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 3 and sys.argv[1] == 'plan':
        print(plan(sys.argv[2]))
    else:
        sys.exit(__doc__)

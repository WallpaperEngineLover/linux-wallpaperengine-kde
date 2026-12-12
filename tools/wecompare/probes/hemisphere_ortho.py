#!/usr/bin/env python3
"""Hemisphere ambient light of a generic4 model in an orthographic scene: item 3797107170's HS model alone, no lights,
skylight red and ambient green (<out>/9100040), plus the same with the two colours swapped (<out>/9100041), which is what
a reflected up vector would draw. Render 9100040 in live WE and both in this engine, then `read`.

    hemisphere_ortho.py make <root>
    hemisphere_ortho.py read <we frame> <ours 9100040.png> <ours 9100041.png> [side.png]
"""
import json
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

ITEM = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/3797107170'
BOX = (840, 360, 1080, 740)


def make(root):
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(root, '9100040')
    shutil.rmtree(out, ignore_errors=True)
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', ITEM + '/scene.pkg', out], check=True, stdout=subprocess.DEVNULL)
    project = json.load(open(ITEM + '/project.json'))
    project.pop('workshopid', None)
    project['title'] = 'hemisphere probe'
    json.dump(project, open(out + '/project.json', 'w'))
    scene = json.load(open(out + '/scene.json'))
    general = scene['general']
    general.update(skylightcolor='1 0 0', ambientcolor='0 1 0', bloom=False, clearcolor='0.2 0.2 0.2')
    general.pop('lightconfig', None)
    model = next(o for o in scene['objects'] if o.get('id') == 36)
    model.pop('parent', None)
    model.update(angles='0.55851 0 0', scale='487.2 456 800')
    model['origin'] = '%g %g -1100' % (general['orthogonalprojection']['width'] / 2, general['orthogonalprojection']['height'] / 2 - 200)
    scene['objects'] = [model]
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)
    swapped = os.path.join(root, '9100041')
    shutil.rmtree(swapped, ignore_errors=True)
    shutil.copytree(out, swapped)
    general.update(skylightcolor='0 1 0', ambientcolor='1 0 0')
    json.dump(scene, open(swapped + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path, swapped_path, side=None):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    images = {'WE': we, 'ours': Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050)),
              'reflected up': Image.open(swapped_path).convert('RGB').crop((0, 0, 1916, 1050))}
    arrays = {k: np.asarray(v.crop(BOX)).astype(float) for k, v in images.items()}
    background = arrays['WE'][0, 0]
    mask = np.zeros(arrays['WE'].shape[:2], bool)
    for a in arrays.values():
        mask |= np.abs(a - background).max(2) > 12
    rows = np.where(mask.any(1))[0]
    top, bottom = rows[:len(rows) // 3], rows[-len(rows) // 3:]
    for name, a in arrays.items():
        print('%-13s diff vs WE on the model %5.2f  top third RGB %s  bottom third RGB %s' % (
            name, np.abs(a - arrays['WE'])[mask].mean(), a[top][mask[top]].mean(0).round(1), a[bottom][mask[bottom]].mean(0).round(1)))
    if side:
        sheet = Image.new('RGB', (480 * 3, 760))
        for i, name in enumerate(images):
            sheet.paste(images[name].crop(BOX).resize((480, 760)), (480 * i, 0))
        sheet.save(side)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 5 and sys.argv[1] == 'read':
        read(*sys.argv[2:6])
    else:
        print(__doc__)
        sys.exit(1)

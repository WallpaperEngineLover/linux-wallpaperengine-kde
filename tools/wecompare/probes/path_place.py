#!/usr/bin/env python3
"""WE 2.9: where a layer bent along a path lies. The path object stands in for the layer's parent (wallpaper64 2.9.72 `sub_140240F30`),
so the path's origin, angles, scale and own parent count, the layer's parent does not; its children keep to its unbent place. Images and
texts of every pathdeformmode, for live WE 2.9 (WE_INSTALL=we29) and this engine. `read` prints the mean difference per case.

    path_place.py make <outdir> images|texts
    path_place.py read <we frame> <ours png> images|texts
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

CURVE = {"closed": False, "points": [{"position": "0 0 0", "mode": 0}, {"position": "150 90 0", "mode": 0}, {"position": "300 0 0", "mode": 0}]}
OPACITY = {"file": "effects/opacity/effect.json", "id": 900, "name": "", "passes": [{"constantshadervalues": {"alpha": 0.5}}]}
# name, path settings, layer settings, extra objects; the cells are 480 x 360, the path starts at 100 100 of its cell
IMAGES = [
    ('both origins', {}, {'origin': '30 20 0'}, []),
    ('turned path', {'angles': '0 0 0.4', 'scale': '0.8 1.4 1'}, {}, []),
    ('parent of layer', {}, {'parent': 'group', 'scale': '0.8 0.8 1'}, [('group', '60 -70 0', '0 0 0.5')]),
    ('parent of path', {'origin': '40 0 0', 'parent': 'group'}, {}, [('group', 'cell', '0 0 0.3')]),
    ('aligned', {}, {'alignment': 'left', 'scale': '0.7 0.7 1'}, []),
    ('effect', {}, {'origin': '0 40 0', 'effects': [OPACITY]}, []),
    ('child', {}, {'child': True}, []),
    ('fullpath', {}, {'pathdeformmode': 2, 'angles': '0 0 -0.2'}, []),
    ('blended', {}, {'colorBlendMode': 9, 'origin': '0 -30 0'}, []),
    ('hidden path', {'visible': False}, {'origin': '10 10 0'}, []),
]
TEXTS = [('mode %d' % mode, {}, {'pathdeformmode': mode, 'origin': '30 20 0'}, []) for mode in range(5)] + [
    ('3 turned path', {'angles': '0 0 0.4'}, {'pathdeformmode': 3}, []),
    ('3 parent', {}, {'pathdeformmode': 3, 'parent': 'group'}, [('group', '60 -70 0', '0 0 0.5')]),
    ('3 effect', {}, {'pathdeformmode': 3, 'origin': '0 40 0', 'effects': [OPACITY]}, []),
    ('0 parent', {}, {'pathdeformmode': 0, 'parent': 'group'}, [('group', '60 -70 0', '0 0 0.5')]),
    ('4 turned path', {'angles': '0 0 0.4', 'scale': '0.8 1.4 1'}, {'pathdeformmode': 4, 'scale': '1.2 1 1'}, []),
]
CASES = {'images': IMAGES, 'texts': TEXTS}


def cell(index):
    return index % 4 * 480, index // 4 * 360


def make(out, kind):
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    for folder in ('fonts', 'materials', 'models'):
        os.makedirs(os.path.join(out, folder), exist_ok=True)
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    for folder in ('materials', 'shaders'):
        shutil.copytree(assets + '/effects/opacity/' + folder, os.path.join(out, folder), dirs_exist_ok=True)
    json.dump({"passes": [{"shader": "genericimage4", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "textures": ["util/clouds_256"]}]}, open(out + '/materials/bent.json', 'w'))
    json.dump({"autosize": False, "material": "materials/bent.json"}, open(out + '/models/bent.json', 'w'))
    objects = [{"id": 1, "name": "back", "image": "models/util/solidlayer.json", "origin": "960 540 0", "size": "1920 1080", "color": "0.1 0.15 0.3", "visible": True}]

    for index, (name, path, layer, groups) in enumerate(CASES[kind]):
        x, y = cell(index)
        ident = 100 + 10 * index
        at = '%d %d 0' % (x + 100, y + 100)
        for number, (_, origin, angles) in enumerate(groups):
            objects.append({"id": ident + 5 + number, "name": "group", "origin": at if origin == 'cell' else origin, "angles": angles, "scale": "1 1 1", "visible": True})
        settings = {"origin": at, **path}
        if 'parent' in settings:
            settings['parent'] = ident + 5
        objects.append({"id": ident, "name": "path " + name, "visible": True, "path": CURVE, **settings})
        settings = dict(layer)
        child = settings.pop('child', False)
        if 'parent' in settings:
            settings['parent'] = ident + 5
        shape = {"image": "models/bent.json", "size": "260 50", "color": "1 0.8 0.5"} if kind == 'images' else \
            {"text": "Bent text", "font": "fonts/mono.ttf", "pointsize": 12.0, "color": "1 1 1", "horizontalalign": "center", "verticalalign": "center",
             "padding": "8 8", "size": "260 60"}
        objects.append({"id": ident + 1, "name": name, "origin": "0 0 0", "visible": True, "pathdeform": True, "pathdeformsource": ident, "pathdeformmode": 0,
                        "pathdeformprogress": 0.5, **shape, **settings})
        if child:
            objects.append({"id": ident + 2, "name": "child", "image": "models/util/solidlayer.json", "origin": "%d %d 0" % (x + 200, y + 250), "size": "60 60",
                            "color": "0 1 0", "parent": ident + 1, "visible": True})

    json.dump({"file": "scene.json", "type": "scene", "title": "path place"}, open(out + '/project.json', 'w'))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False, "camerafade": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path, kind):
    we = np.asarray(Image.open(we_path).convert('RGB').crop((4, 30, 1920, 1080))).astype(float)
    ours = np.asarray(Image.open(ours_path).convert('RGB').resize((1920, 1058))).astype(float)[:1050, :1916]
    d = np.abs(we - ours).max(axis=2)
    for index, (name, *_) in enumerate(CASES[kind]):
        x, y = cell(index)
        top, bottom = int((1080 - y - 360) * 1058 / 1080), int((1080 - y) * 1058 / 1080)
        print('%-16s mean %.2f' % (name, d[max(top, 0):bottom, x:x + 480].mean()))


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make' and sys.argv[3] in CASES:
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 5 and sys.argv[1] == 'read' and sys.argv[4] in CASES:
        read(*sys.argv[2:5])
    else:
        sys.exit(__doc__)

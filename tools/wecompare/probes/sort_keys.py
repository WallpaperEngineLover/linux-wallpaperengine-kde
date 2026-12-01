#!/usr/bin/env python3
"""Draw order keys against live WE: the scene's `customsortorder` with per object `sortorder`, and the animation layer keys `autosort` and `index`.

    sort_keys.py make <outdir> --sort plain|custom|custom-transparent
    sort_keys.py make <outdir> --layers <variant>          (puppets of 2321732083 and 2765364591, `sort_keys.py layers` lists the variants)
    sort_keys.py read <png>                                 colours at the overlap of the sort scene

--sort: three overlapping solid layers (red, green, blue, scene.json order) with `sortorder` 3, 1, 2. `plain` leaves `customsortorder` off,
`custom` turns it on (objects draw by their sortorder, sub_14018AAC0), `custom-transparent` also sets `transparentsorting` (the
sortorder is only used without it). The colour at the middle of the overlap is the layer drawn last; `read` prints it.

--layers: 2321732083's `samurai` puppet has four animation layers; a variant edits them (additive flags, `autosort`, `index`), which
changes the order PuppetRig::addLayer puts them in (sub_1401FCC20: autosort goes after the last non additive layer, index at that
position, otherwise last). The pose depends on the order, but it also moves: score it with `phase_scan.py` (REFS=<refs>
LWE_WORKSHOP_DIR=<root> phase_scan.py <out> <scene>) and expect the noise floor at some offset when both engines order the layers alike.

Run live WE on a scene folder with `render_we.py <dir>` and ours with `LWE_WORKSHOP_DIR=<root> render_ours.sh <out> <name>`.
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

SOLID = "models/util/solidlayer.json"
COLORS = [("red", "1 0 0", 3, 760), ("green", "0 1 0", 1, 960), ("blue", "0 0 1", 2, 1160)]
SORT_VARIANTS = ("plain", "custom", "custom-transparent")
WORKSHOP = '/workspace/SteamLibrary/steamapps/workshop/content/431960'
SAMURAI = WORKSHOP + '/2321732083/scene.pkg'
# item, object name, variants: edits per animation layer index. 2765364591's `ice_pikmin` has two non additive layers of full blend, the
# later one covers the first, so the order shows in the pose; 2321732083's samurai has four, the variants barely move it
ITEMS = {'samurai': ('2321732083', 'samurai'), 'pikmin': ('2765364591', 'ice_pikmin')}
PIKMIN_VARIANTS = {
    'pikmin-base': {},
    'pikmin-index-first': {1: {'index': 0}},
    'pikmin-autosort-first': {0: {'additive': True}, 1: {'autosort': True}},
    'pikmin-autosort-second': {1: {'autosort': True}},
    'pikmin-additive-first': {0: {'additive': True}},
}
LAYER_VARIANTS = {
    'base': {},
    'autosort-last': {3: {'autosort': True}, 0: {'additive': True}},
    'autosort-middle': {2: {'autosort': True}, 1: {'additive': True}},
    'index-first': {3: {'index': 0}},
    'additive-all': {0: {'additive': True}, 1: {'additive': True}, 2: {'additive': True}, 3: {'autosort': True}},
}
LAYER_VARIANTS.update(PIKMIN_VARIANTS)
# two static layers of samurai (animations 60 and 80, full blend, rate 0): the later non additive layer covers the earlier one, so the pose
# shows the order PuppetRig::addLayer chose. ice_pikmin is a 3D scene whose camera differs from WE, useless for this
DUO_VARIANTS = {
    'duo-base': {},
    'duo-index-first': {1: {'index': 0}},
    'duo-autosort-second': {1: {'autosort': True}},
    'duo-autosort-first': {0: {'autosort': True}},
    'duo-additive-first': {0: {'additive': True}},
    'duo-additive-first-autosort': {0: {'additive': True}, 1: {'autosort': True}},
}
LAYER_VARIANTS.update(DUO_VARIANTS)
# `-still`: every layer's rate is 0, the pose no longer depends on the time, only on the order of the layers
LAYER_VARIANTS.update({name + '-still': dict(edits) for name, edits in PIKMIN_VARIANTS.items()})


def make_sort(out, kind):
    os.makedirs(out, exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "sort " + kind, "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, (name, color, order, x) in enumerate(COLORS):
        objects.append({"id": 10 + i, "name": name, "image": SOLID, "origin": "%d 540 0" % x, "size": "600 600", "color": color, "visible": True,
                        "sortorder": order})
    general = {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False, "cameraparallax": False,
               "customsortorder": kind != 'plain'}
    if kind == 'custom-transparent':
        general["transparentsorting"] = True
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"}, "general": general, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


def make_layers(out, variant):
    here = os.path.dirname(os.path.abspath(__file__))
    item, name = ITEMS['pikmin' if variant.startswith('pikmin') else 'samurai']
    pkg = '%s/%s/scene.pkg' % (WORKSHOP, item)
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', pkg, out], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(['cp', os.path.dirname(pkg) + '/project.json', out + '/project.json'], check=True)
    path = out + '/scene.json'
    import re
    scene = json.loads(re.sub(r',(\s*[}\]])', r'\1', open(path, encoding='utf-8-sig').read()))
    obj = next(o for o in scene['objects'] if o.get('name') == name)
    if variant.startswith('solo'):
        obj['animationlayers'] = [obj['animationlayers'][int(variant[4])]]
        obj['animationlayers'][0].update({'blend': 1.0, 'rate': 0.0, 'additive': False})
    elif variant.startswith('tri'):
        # layers: 60 (full), 80 (additive), 63 (full, autosort in the second variant): autosort puts the last one after the last non additive
        # layer, which is the first, so the additive 80 ends up after it instead of before
        keep = [obj['animationlayers'][i] for i in (0, 2, 1)]
        for layer in keep:
            layer.update({'blend': 1.0, 'rate': 0.0, 'additive': False})
        keep[1]['additive'] = True
        keep[2]['autosort'] = variant == 'tri-autosort'
        obj['animationlayers'] = keep
    elif not variant.startswith('duo'):
        for index, edits in LAYER_VARIANTS[variant].items():
            obj['animationlayers'][index].update(edits)
    if variant.startswith('duo'):
        obj['animationlayers'] = [obj['animationlayers'][0], obj['animationlayers'][2]]
        for layer in obj['animationlayers']:
            layer.update({'blend': 1.0, 'rate': 0.0, 'additive': False})
    for index, edits in (LAYER_VARIANTS[variant].items() if variant in LAYER_VARIANTS else ()):
        if variant.startswith('duo'):
            obj['animationlayers'][index].update(edits)
    if variant.endswith('-still'):
        for layer in obj['animationlayers']:
            layer['rate'] = 0.0
    json.dump(scene, open(path, 'w'))


def read(path):
    img = np.asarray(Image.open(path).convert('RGB'))
    h, w = img.shape[:2]
    for label, x in (('red/green only', 760), ('green/blue only', 1160), ('all three', 960)):
        px = img[int(h / 2), int(x / 1920 * w)]
        print('%-20s %s' % (label, tuple(int(v) for v in px)))


if __name__ == '__main__':
    args = sys.argv[1:]
    if args[:1] == ['layers']:
        for name, edits in LAYER_VARIANTS.items():
            print(name, edits)
    elif len(args) >= 3 and args[0] == 'make' and args[2] == '--sort':
        make_sort(args[1], args[3])
    elif len(args) >= 3 and args[0] == 'make' and args[2] == '--layers':
        make_layers(args[1], args[3])
    elif len(args) == 2 and args[0] == 'read':
        read(args[1])
    else:
        sys.exit(__doc__)

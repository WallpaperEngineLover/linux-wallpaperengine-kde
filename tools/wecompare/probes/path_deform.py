#!/usr/bin/env python3
"""WE 2.9 path deformation: images laid along path objects as ribbons (fitted with and without alignment, to the
progress, the whole path revealed with a feather, open and closed paths, custom width and length), for live WE 2.9
(WE_INSTALL=we29) and this engine. `--effect` makes the effect case instead: the autosize background image with an
opacity effect, once deformed and once flat. `--facing` makes a perspective scene with ribbons in the path's plane
and facing the eye (pathdeformorientation 0 / 1), flat and tilted. `--with=<a>,<b>` gives the deformed images more to do:
`color` (tint and alpha), `opacity` (an effect), `blend` / `additive` (colorBlendMode 9 / 31), `fog`, `light` (a lit material
and a light) and `reader` (another layer shows the buffer of one of them, `hidden` with that one hidden); it goes with
`--effect` too. `read` prints the mean difference per region.

    path_deform.py make <outdir> [--effect | --facing] [--with=...]
    path_deform.py read <we frame> <ours png> [--effect | --facing]
"""
import copy
import json
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OPEN = [(0, 0), (200, 150), (400, 0), (600, 150)]
CLOSED = [(0, 0), (250, 0), (250, 200), (0, 200)]
PATHS = [(80, CLOSED, True, 100, 780), (81, OPEN, False, 700, 800), (82, OPEN, False, 1250, 800),
         (83, CLOSED, True, 100, 330), (84, OPEN, False, 700, 350), (85, OPEN, False, 1250, 350)]
IMAGES = [
    (200, 80, dict(pathdeformprogress=0.3, pathdeformlength=500, pathdeformwidth=40)),
    (201, 81, dict(pathdeformmode=2, pathdeformprogress=0.6, pathdeformfeather=100)),
    (202, 82, dict(pathdeformprogress=0.5, pathdeformalignstart=False, pathdeformalignend=False, pathdeformlength=300)),
    (203, 83, dict(pathdeformmode=1, pathdeformprogress=0.8, pathdeformwidth=30)),
    (204, 84, dict(pathdeformprogress=0.0, pathdeformalignstart=False)),
    (205, 85, dict(pathdeformprogress=0.5)),
]
REGIONS = {'200': (0, 50, 420, 400), '203': (0, 420, 420, 820), '201': (620, 50, 1150, 330),
           '202': (1350, 50, 1700, 330), '204': (620, 500, 1150, 780), '205': (1300, 500, 1750, 780)}
FACING = [(90, 120, 650, 0, '0 0 0', '0 0 0'), (91, 1000, 650, 1, '0 0 0', '0 0 0'),
          (92, 120, -75, 0, '1.3 0 0', '0 300 0'), (93, 1000, -75, 1, '1.3 0 0', '0 300 0')]
FACING_REGIONS = {'flat 0': (0, 0, 960, 529), 'flat 1': (960, 0, 1920, 529), 'tilted 0': (0, 529, 960, 1058),
                  'tilted 1': (960, 529, 1920, 1058)}
EFFECT_REGIONS = {'deformed': (1150, 450, 1920, 850), 'flat': (0, 0, 1150, 1058)}


def path(pid, points, closed, dx, dy):
    return {"id": pid, "name": "p%d" % pid, "origin": "0 0 0", "visible": True,
            "path": {"closed": closed, "points": [{"position": "%g %g 0" % (x + dx, y + dy), "mode": 0} for x, y in points]}}


def make_facing(scene, background):
    scene['general']['orthogonalprojection'] = None
    scene['general'].update(fov=50.0, nearz=1.0, farz=10000.0, zoom=1.0)
    scene['camera'] = {"center": "960 540 0", "eye": "960 540 1160", "up": "0 1 0"}
    objects = [background]
    for pid, dx, dy, orientation, angles, origin in FACING:
        objects.append(path(pid, OPEN, False, dx, dy))
        objects.append({"id": pid + 200, "name": "f%d" % pid, "image": "models/deform.json", "origin": origin, "angles": angles,
                        "size": "400 120", "visible": True, "pathdeform": True, "pathdeformsource": pid,
                        "pathdeformmode": 2, "pathdeformorientation": orientation})
    return objects


def add_more(out, scene, more):
    bent = [o for o in scene['objects'] if o.get('pathdeform') or o.get('name') == 'flat']
    general = scene['general']
    for image in bent:
        if 'color' in more:
            image.update(color="1 0.5 0.5", alpha=0.5)
        if 'opacity' in more:
            image['effects'] = [{"file": "effects/opacity/effect.json", "id": 700 + image['id'], "name": "", "passes": [{"constantshadervalues": {"alpha": 0.8}}]}]
        if 'blend' in more or 'additive' in more:
            image['colorBlendMode'] = 9 if 'blend' in more else 31
    if 'fog' in more:
        general.update(fogdistance=True, fogdistancecolor="0 0 1", fogdistancestart=0.0, fogdistanceend=4000.0, fogdistancestartdensity=0.0,
                       fogdistanceenddensity=1.0)
    if 'light' in more:
        material = json.load(open(out + '/materials/deform.json'))
        material['passes'][0].setdefault('combos', {})['LIGHTING'] = 1
        json.dump(material, open(out + '/materials/deform.json', 'w'))
        general.update(ambientcolor="0.2 0.2 0.2", skylightcolor="0.2 0.2 0.2")
        scene['objects'].append({"id": 300, "name": "light", "light": "lpoint", "color": "1 0.8 0.3", "intensity": 3.0, "radius": 900.0, "exponent": 1.0,
                                 "origin": "900 700 200", "visible": True})
    if 'reader' in more or 'hidden' in more:
        json.dump({"passes": [{"shader": "genericimage2", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                               "depthwrite": "disabled", "textures": ["_rt_imageLayerComposite_201_a"]}]}, open(out + '/materials/reader.json', 'w'))
        json.dump({"autosize": False, "material": "materials/reader.json", "width": 400, "height": 80}, open(out + '/models/reader.json', 'w'))
        next(o for o in bent if o['id'] == 201)['visible'] = 'hidden' not in more
        scene['objects'].append({"id": 310, "name": "reader", "image": "models/reader.json", "origin": "900 560 0", "size": "800 160", "visible": True,
                                 "dependencies": [201]})


def make(out, effect, facing=False, more=()):
    os.system('%s %s/material_blending.py make %s --no-tiles' % (sys.executable, HERE, out))
    scene = json.load(open(out + '/scene.json'))
    background = scene['objects'][0]
    material = json.load(open(out + '/materials/centurion 1080p.json'))
    material['passes'][0]['shader'] = 'genericimage4'
    json.dump(material, open(out + '/materials/deform.json', 'w'))
    json.dump({"autosize": False, "material": "materials/deform.json"}, open(out + '/models/deform.json', 'w'))
    paths = [path(*p) for p in PATHS]
    images = []
    for oid, source, settings in IMAGES:
        image = {"id": oid, "name": "d%d" % oid, "image": "models/deform.json", "origin": "0 0 0", "size": "400 80",
                 "visible": True, "pathdeform": True, "pathdeformsource": source}
        image.update(settings)
        images.append(image)
    if effect:
        paths = [p for p in paths if p['id'] == 85]
        bent = images[-1]
        bent.update(image=background['image'], size='400 140',
                    effects=[{"file": "effects/opacity/effect.json", "id": 900, "name": "", "passes": [{"constantshadervalues": {"alpha": 0.2}}]}])
        flat = copy.deepcopy(bent)
        flat.update(id=206, name='flat', pathdeform=False, origin='500 300 0')
        flat.pop('pathdeformsource')
        images = [bent, flat]
    scene['objects'] = make_facing(scene, background) if facing else [background] + paths + images
    add_more(out, scene, more)
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)
    project = json.load(open(out + '/project.json'))
    project['title'] = 'path deform'
    json.dump(project, open(out + '/project.json', 'w'))


def read(we_path, ours_path, effect, facing=False):
    we = np.asarray(Image.open(we_path).convert('RGB').crop((4, 30, 1924, 1088))).astype(float)
    ours = np.asarray(Image.open(ours_path).convert('RGB').resize((1920, 1058))).astype(float)
    d = np.abs(we - ours).max(axis=2)
    print('whole mean %.2f' % np.abs(we - ours).mean())
    for name, (x0, y0, x1, y1) in (FACING_REGIONS if facing else EFFECT_REGIONS if effect else REGIONS).items():
        region = d[y0:y1, x0:x1]
        print('%-8s mean %.2f  >48: %d' % (name, region.mean(), (region > 48).sum()))


if __name__ == '__main__':
    effect = '--effect' in sys.argv
    facing = '--facing' in sys.argv
    more = [word for a in sys.argv[1:] if a.startswith('--with=') for word in a[7:].split(',')]
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if len(args) == 2 and args[0] == 'make':
        make(args[1], effect, facing, more)
    elif len(args) == 3 and args[0] == 'read':
        read(args[1], args[2], effect, facing)
    else:
        sys.exit(__doc__)

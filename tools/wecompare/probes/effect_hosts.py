#!/usr/bin/env python3
"""Effects on layers that are not plain images: text, solid and particle layers, live WE against this engine.

    effect_hosts.py make <outdir>
    effect_hosts.py read <we frame> <ours png>        per tile mean difference

Twelve tiles in a 4 x 3 grid on a grey clear colour, one effect each (constants a third of the way into their range, like effects_static.py):
a text layer with blur, twirl and tint; a solid layer with skew, transform and opacity; a halo burst (particle layer) with blur, skew and tint;
and the same three hosts without an effect as the reference of what the effect has to change.
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import effects_static as es  # noqa: E402

COLS = 4


def tiles():
    return [('text', 'blur'), ('text', 'twirl'), ('text', 'tint'), ('text', None),
            ('solid', 'skew'), ('solid', 'transform'), ('solid', 'opacity'), ('solid', None),
            ('particle', 'blur'), ('particle', 'skew'), ('particle', 'tint'), ('particle', None)]


def centre(i):
    return 240 + (i % COLS) * 480, 900 - (i // COLS) * 340


def make(out):
    os.makedirs(out + '/fonts', exist_ok=True)
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    shutil.copy(es.ASSETS + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "effect hosts", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["particle/halo"]}]}, open(out + '/materials/particle/hosts.json', 'w'))
    json.dump({"emitter": [{"name": "sphererandom", "id": 1, "rate": 0, "instantaneous": 12, "distancemax": 70, "distancemin": 30, "origin": "0 0 0"}],
               "initializer": [{"name": "lifetimerandom", "min": 100000, "max": 100000}, {"name": "sizerandom", "min": 60, "max": 60},
                               {"name": "colorrandom", "min": "255 120 40", "max": "255 120 40"}],
               "operator": [], "renderer": [{"name": "sprite"}], "material": "materials/particle/hosts.json", "maxcount": 12, "flags": 0,
               "starttime": 0}, open(out + '/particles/hosts.json', 'w'), indent=1)
    objects = []
    for i, (kind, effect) in enumerate(tiles()):
        x, y = centre(i)
        base = {"id": 100 + i, "name": "t%d_%s_%s" % (i, kind, effect), "origin": "%d %d 0" % (x, y), "scale": "1 1 1", "angles": "0 0 0", "visible": True}
        if kind == 'text':
            base.update({"text": "WE", "font": "fonts/mono.ttf", "pointsize": 110.0, "color": "1 0.9 0.3", "alpha": 1.0, "horizontalalign": "center",
                         "verticalalign": "center", "padding": 0, "size": "380 200", "maxwidth": 380})
        elif kind == 'solid':
            base.update({"image": "models/util/solidlayer.json", "size": "330 180", "color": "0.2 0.7 1.0", "alpha": 1.0})
        else:
            base.update({"particle": "particles/hosts.json"})
        if effect:
            entry, _ = es.effect_entry(out, effect, None, False, i, 0, True)
            base["effects"] = [entry]
        objects.append(base)
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.25 0.25 0.3", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = np.asarray(we.crop((4, 30, we.width, we.height)).resize((1916, 1050))).astype(float)
    ours = np.asarray(Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, (kind, effect) in enumerate(tiles()):
        x, y = centre(i)
        box = (int((x - 235) * kx), int((1080 - y - 165) * ky), int((x + 235) * kx), int((1080 - y + 165) * ky))
        a, b = we[box[1]:box[3], box[0]:box[2]], ours[box[1]:box[3], box[0]:box[2]]
        d = np.abs(a - b)
        print('%-9s %-10s mean diff %6.2f  big %.4f  we mean %6.2f ours mean %6.2f' % (kind, effect, d.mean(), (d.max(2) > 30).mean(), a.mean(), b.mean()))


if __name__ == '__main__':
    if len(sys.argv) in (3, 4) and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

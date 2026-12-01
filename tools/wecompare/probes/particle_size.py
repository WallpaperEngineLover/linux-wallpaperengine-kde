#!/usr/bin/env python3
"""One halo particle per cell at fixed sizes, live WE against this engine (large particles are what the random preview scenes differ on).

    particle_size.py make <outdir> [case]
    particle_size.py read <we frame> <ours png>

Case `rope`: six rope / ropetrail variants falling with the refract material (cells 0-3) or a plain translucent one (4, 5).
Cases: `halo` (material particle/halo, translucent), `additive`, `refract` (genericparticle with REFRACT 1, a white texture and a flat grey clear colour: the particle is
the framebuffer's colour times its own colour, so the cell's brightness shows how the engine samples the framebuffer). Six cells in a 3 x 2 grid on a black background, sizes 20 to 600; `read`
prints, per cell, the lit area (grey above 40) and the mean brightness of the window in both frames.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

SIZES = [20, 60, 120, 250, 400, 600]
CENTRES = [(320, 810), (960, 810), (1600, 810), (320, 270), (960, 270), (1600, 270)]


def make(out, case='halo'):
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "particle size", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, size in enumerate(SIZES):
        if case == 'refract':
            material = {"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                                    "shader": "genericparticle", "combos": {"REFRACT": 1, "CUTOUT": 0},
                                    "constantshadervalues": {"ui_editor_properties_refract_amount": 0.0, "ui_editor_properties_overbright": 1},
                                    "textures": ["util/white", "particle/beam/hose_4_normal"]}]}
        else:
            material = {"passes": [{"blending": "additive" if case == 'additive' else "translucent", "cullmode": "nocull", "depthtest": "disabled",
                                    "depthwrite": "disabled", "shader": "genericparticle", "textures": ["particle/halo"]}]}
        json.dump(material, open(out + '/materials/particle/m%d.json' % i, 'w'))
        json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": 0, "instantaneous": 1, "distancemax": "0 0 0", "distancemin": "0 0 0", "origin": "0 0 0"}],
                   "initializer": [{"name": "lifetimerandom", "min": 100000, "max": 100000}, {"name": "sizerandom", "min": size, "max": size},
                                   {"name": "colorrandom", "min": "255 255 255", "max": "255 255 255"}],
                   "operator": [], "renderer": [{"name": "sprite"}], "material": "materials/particle/m%d.json" % i, "maxcount": 1, "flags": 0,
                   "starttime": 0}, open(out + '/particles/p%d.json' % i, 'w'), indent=1)
        x, y = CENTRES[i]
        objects.append({"id": 20 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": "%d %d 0" % (x, y), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.2 0.2 0.2" if case == 'refract' else "0 0 0", "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def make_rope(out, case):
    """A falling rope (`ropetrail`/`rope`) of 12 particles per second with the refract material, one per cell, on a grey clear colour."""
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "rope", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    renderers = [{"name": "rope", "id": 1}, {"name": "rope", "id": 1, "uvscale": 2, "uvscrolling": True, "uvsmoothing": False},
                 {"name": "ropetrail", "id": 1, "length": 0.5, "segments": 6}, {"name": "ropetrail", "id": 1, "length": 0.5, "segments": 6, "fadealpha": True},
                 {"name": "rope", "id": 1}, {"name": "ropetrail", "id": 1, "length": 0.5}]
    for i, renderer in enumerate(renderers):
        refract = i < 4
        material = {"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                                "shader": "genericparticle", "combos": {"REFRACT": 1 if refract else 0, "CUTOUT": 0},
                                "constantshadervalues": {"ui_editor_properties_refract_amount": 0.0, "ui_editor_properties_overbright": 1},
                                "textures": ["util/white", "particle/beam/hose_4_normal"]}]}
        json.dump(material, open(out + '/materials/particle/m%d.json' % i, 'w'))
        json.dump({"emitter": [{"name": "sphererandom", "id": 2, "rate": 12, "distancemax": 4, "distancemin": 0, "origin": "0 0 0"}],
                   "initializer": [{"name": "lifetimerandom", "min": 1, "max": 1}, {"name": "sizerandom", "min": 40, "max": 40},
                                   {"name": "colorrandom", "min": "255 255 255", "max": "255 255 255"},
                                   {"name": "velocityrandom", "min": "0 -200 0", "max": "0 -200 0"}],
                   "operator": [{"name": "movement", "drag": 0, "gravity": "0 0 0"}], "renderer": [renderer],
                   "material": "materials/particle/m%d.json" % i, "maxcount": 64, "flags": 0, "starttime": 0},
                  open(out + '/particles/p%d.json' % i, 'w'), indent=1)
        x, y = CENTRES[i]
        objects.append({"id": 20 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": "%d %d 0" % (x, y + 150), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.2 0.2 0.2", "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = np.asarray(we.crop((4, 30, we.width, we.height)).resize((1916, 1050))).astype(float)
    ours = np.asarray(Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i, size in enumerate(SIZES):
        x, y = CENTRES[i]
        box = (int((x - 320) * kx), int((1080 - y - 270) * ky), int((x + 320) * kx), int((1080 - y + 270) * ky))
        a, b = (img[box[1]:box[3], box[0]:box[2]].max(2) for img in (we, ours))
        print('size %3d  lit area WE %7d ours %7d  mean WE %6.2f ours %6.2f  peak WE %3.0f ours %3.0f' % (size, (a > 40).sum(), (b > 40).sum(), a.mean(), b.mean(), a.max(), b.max()))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        case = sys.argv[3] if len(sys.argv) > 3 else 'halo'
        (make_rope if case == 'rope' else make)(sys.argv[2], case)
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

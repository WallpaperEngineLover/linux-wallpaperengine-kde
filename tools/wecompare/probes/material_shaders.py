#!/usr/bin/env python3
"""Material shaders that no library item (or only one or two) names, drawn on image layers over a black clear colour:
`minimal`, `minimalalpha`, `generic`, `genericimage3` and `genericimage4` without lighting.

    material_shaders.py make <outdir> [more]
    material_shaders.py read <we frame> <ours png>        per tile mean difference

Each tile is an `autosize` image layer with a material of its own (models/ms_<name>.json -> materials/ms_<name>.json) on Knight's background
picture scaled to 600 x 400 scene units (autosize ignores `size`), 3 x 3 tiles.
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
TEX = "centurion 1080p_bg"


def pas(shader, blending="translucent", combos=None, constants=None, textures=None):
    return {"blending": blending, "combos": combos or {}, "constantshadervalues": constants or {}, "cullmode": "nocull", "depthtest": "disabled",
            "depthwrite": "disabled", "shader": shader, "textures": textures or [TEX]}


CELLS = [
    ("minimal", pas("minimal")),
    ("minimal_additive", pas("minimal", "additive")),
    ("minimalalpha_half", pas("minimalalpha", constants={"alpha": 0.5})),
    ("generic", pas("generic")),
    ("generic_tint", pas("generic", combos={"DIFFUSETINT": 1}, constants={"color": "1 0.3 0.3", "alpha": 0.6})),
    ("genericimage3", pas("genericimage3", combos={"LIGHTING": 0})),
    ("genericimage4", pas("genericimage4", combos={"LIGHTING": 0, "FOG": 0})),
]
# `more`: the shaders no item and no editor material names, on an image layer (each draws something or nothing; the two engines have to agree)
MORE = [
    ("flatpoint", pas("flatpoint")),
    ("wireframe", pas("wireframe")),
    ("occlusiontest", pas("occlusiontest")),
    ("volumetricsback", pas("volumetricsback")),
    ("volumetricsfront", pas("volumetricsfront")),
    ("puppettexturechannels", pas("puppettexturechannels", textures=[TEX, TEX])),
]
COLS = 3


def make(out, case='base'):
    global CELLS
    if case == 'more':
        CELLS = MORE
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "material shaders", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = []
    for i, (name, p) in enumerate(CELLS):
        json.dump({"passes": [p]}, open(out + '/materials/ms_%s.json' % name, 'w'), indent=1)
        json.dump({"autosize": True, "material": "materials/ms_%s.json" % name}, open(out + '/models/ms_%s.json' % name, 'w'))
        x, y = 340 + (i % COLS) * 620, 800 - (i // COLS) * 420
        objects.append({"id": 10 + i, "name": name, "image": "models/ms_%s.json" % name, "origin": "%d %d 0" % (x, y), "scale": "0.3125 0.37037 1",
                        "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.05 0.1 0.2", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for i in range(max(len(CELLS), len(MORE))):
        name = CELLS[i][0] + ('' if i >= len(MORE) else ' | ' + MORE[i][0]) if i < len(CELLS) else MORE[i][0]
        x, y = 340 + (i % COLS) * 620, 800 - (i // COLS) * 420
        x0, x1, y0, y1 = int((x - 290) * kx), int((x + 290) * kx), int((1080 - y - 190) * ky), int((1080 - y + 190) * ky)
        d = np.abs(a[y0:y1, x0:x1] - b[y0:y1, x0:x1])
        print('%-20s mean diff %6.2f  big %.3f  we mean %5.1f ours mean %5.1f' % (name, d.mean(), (d.max(2) > 30).mean(),
                                                                                  a[y0:y1, x0:x1].mean(), b[y0:y1, x0:x1].mean()))


if __name__ == '__main__':
    if len(sys.argv) in (3, 4) and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else 'base')
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

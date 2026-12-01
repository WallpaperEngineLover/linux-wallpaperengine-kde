#!/usr/bin/env python3
"""The `layerimage` particle emitter as the editor writes it: a bare `{"name": "layerimage", ...}` emitter and the object's
`dependencies` entry `{"id": <source layer>, "index": 0, "type": "emitterimage"}` (the editor's "Image emitter" connection).

    layer_image_emitter.py make <outdir> [mask [load]]            `mask`: the first emitter gets an opacity mask (left half 0, right half 255, an R8 texture
                                                           like the editor's Paint writes) as the connection's `mask`; `load` also adds a hidden
                                                           image layer that uses the texture (the engine only masks with a texture something else loaded)
    layer_image_emitter.py make <outdir> image             the sources are hidden IMAGE layers (a 500x300 picture of white "LWE" on transparent, tinted by the
                                                           layer's `color`) instead of text layers
    layer_image_emitter.py read <we frame> <ours png>      per tile: the covered area of both (pixels well above the background), and how much
                                                           of it overlaps (particles sit at random places, so the letters must agree, not the dots)

Scene 1920x1080 on a dark background: two hidden text layers ("LWE", red and blue, 500x300) are the sources, a particle layer of 5 px
halo particles that never die sits over each. Both engines have to draw the letters out of particles, in the text's colour.
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image, ImageFilter

ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
TILES = [(480, 540, "1 0.2 0.2"), (1440, 540, "0.2 0.6 1")]


def make(out, with_mask=False, load_mask=False, image_source=False):
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    os.makedirs(out + '/fonts', exist_ok=True)
    shutil.copy(ASSETS + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"file": "scene.json", "type": "scene", "title": "layer image emitter", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["particle/halo"]}]}, open(out + '/materials/particle/m.json', 'w'))
    json.dump({"emitter": [{"id": 1, "name": "layerimage", "rate": 4000}],
               "initializer": [{"name": "lifetimerandom", "min": 100000, "max": 100000}, {"name": "sizerandom", "min": 14, "max": 14}],
               "operator": [], "renderer": [{"name": "sprite"}], "material": "materials/particle/m.json", "maxcount": 6000, "flags": 0,
               "starttime": 0}, open(out + '/particles/p.json', 'w'), indent=1)
    objects = []
    if image_source:
        import subprocess
        from PIL import ImageDraw, ImageFont
        os.makedirs(out + '/models', exist_ok=True)
        picture = Image.new('RGBA', (500, 300), (255, 255, 255, 0))
        font = ImageFont.truetype(out + '/fonts/mono.ttf', 160)
        ImageDraw.Draw(picture).text((250, 150), "LWE", font=font, fill=(255, 255, 255, 255), anchor='mm')
        picture.save(out + '/letters.png')
        json.dump({"format": "rgba8888", "nomip": True, "clampuvs": True}, open(out + '/letters.tex-json', 'w'))
        tool = os.environ.get('LWE_EDITOR_TOOL', os.path.dirname(os.path.abspath(__file__)) + '/../../../build/output/lwe-editor-tool')
        subprocess.check_call([tool, 'tex', out + '/letters.png', out + '/materials/letters.tex', out + '/letters.tex-json'])
        json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                               "shader": "genericimage2", "textures": ["letters"]}]}, open(out + '/materials/letters_m.json', 'w'))
        json.dump({"material": "materials/letters_m.json", "autosize": True}, open(out + '/models/letters.json', 'w'))
    for i, (x, y, color) in enumerate(TILES):
        if image_source:
            objects.append({"id": 50 + i, "name": "source%d" % i, "image": "models/letters.json", "origin": "%d %d 0" % (x, y),
                            "scale": "1 1 1", "visible": False, "color": color, "alpha": 1.0})
        else:
            objects.append({"id": 50 + i, "name": "source%d" % i, "origin": "%d %d 0" % (x, y), "visible": False, "text": "LWE", "font": "fonts/mono.ttf",
                            "pointsize": 120.0, "color": color, "alpha": 1.0, "horizontalalign": "center", "verticalalign": "center", "padding": 0,
                            "size": "500 300"})
        record = {"id": 50 + i, "index": 0, "type": "emitterimage"}
        if with_mask and i == 0:
            record["mask"] = "probemask"
        objects.append({"id": 60 + i, "name": "p%d" % i, "particle": "particles/p.json", "origin": "%d %d 0" % (x, y), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "dependencies": [record]})
    if with_mask:
        import subprocess
        half = np.zeros((128, 256, 3), np.uint8)
        half[:, 128:] = 255
        Image.fromarray(half).save(out + '/probemask.png')
        json.dump({"format": "r8", "nomip": True, "clampuvs": True}, open(out + '/probemask.tex-json', 'w'))
        tool = os.environ.get('LWE_EDITOR_TOOL', os.path.dirname(os.path.abspath(__file__)) + '/../../../build/output/lwe-editor-tool')
        subprocess.check_call([tool, 'tex', out + '/probemask.png', out + '/materials/probemask.tex', out + '/probemask.tex-json'])
    if with_mask and load_mask:
        os.makedirs(out + '/models', exist_ok=True)
        json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                               "shader": "genericimage2", "textures": ["probemask"]}]}, open(out + '/materials/probemask_m.json', 'w'))
        json.dump({"material": "materials/probemask_m.json", "autosize": True}, open(out + '/models/probemask.json', 'w'))
        objects.insert(0, {"id": 80, "name": "maskholder", "image": "models/probemask.json", "origin": "100 100 0", "scale": "0.1 0.1 1", "visible": False})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.05 0.05 0.1", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def load(path, we):
    img = Image.open(path).convert('RGB')
    img = img.crop((4, 30, img.width, img.height)) if we else img.crop((0, 0, 1916, 1050))
    return np.asarray(img.resize((1920, 1080)), np.float32)


def mask(img, x, y):
    tile = img[1080 - y - 170:1080 - y + 170, x - 280:x + 280]
    # letters are blurred a little so the random particle positions do not matter
    blurred = np.asarray(Image.fromarray(tile.astype(np.uint8)).filter(ImageFilter.GaussianBlur(6)), np.float32)
    bg = np.array([13, 13, 26], np.float32)
    return np.abs(blurred - bg).max(axis=2) > 25, tile


def read(we_path, ours_path):
    we, ours = load(we_path, True), load(ours_path, False)
    for i, (x, y, color) in enumerate(TILES):
        a, ta = mask(we, x, y)
        b, tb = mask(ours, x, y)
        union = (a | b).sum()
        colour = lambda tile, m: tile[m].mean(axis=0).round(0).astype(int).tolist() if m.any() else None
        print('tile %d: covered WE %d ours %d, overlap %.2f, mean colour WE %s ours %s' %
              (i, a.sum(), b.sum(), (a & b).sum() / union if union else 0.0, colour(ta, a), colour(tb, b)))


if __name__ == '__main__':
    if len(sys.argv) in (3, 4, 5) and sys.argv[1] == 'make':
        make(sys.argv[2], len(sys.argv) > 3 and sys.argv[3] == 'mask', len(sys.argv) > 4 and sys.argv[4] == 'load',
             len(sys.argv) > 3 and sys.argv[3] == 'image')
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

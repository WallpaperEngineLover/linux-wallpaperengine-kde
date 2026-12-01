#!/usr/bin/env python3
"""What `keepaspect` (an object entry of a pass's `usertextures`) and `instance.usertexturereference` do to a user texture
on a layer, in live Wallpaper Engine and in this engine. Same scene machinery as user_texture_cover.py.

    user_texture_flags.py make <root>     writes <root>/9000021 (scene) and <root>/9000022 (the preset that supplies the images)
    user_texture_flags.py read <png> [--we]

Cells (layer 440x220, solid layers of an instanced model; entries of the material pass's `usertextures`):
  0 plain string entry, wide image             (the reference: cover)
  1 object entry {name, keepaspect: false}
  2 object entry {name, keepaspect: true}, wide image
  3 object entry {name, keepaspect: true}, tall image
  4 object entry {name, keepaspect: true}, square image
  5 string entry + instance.usertexturereference {width 1000, height 1000}, wide image
  6 string entry + instance.usertexturereference {width 5000, height 2000}, wide image
  7 object entry {name, keepaspect: true} given in the instance's usertextures, wide image
Each cell prints the cell columns/rows of the 10x10 test grid that stay visible, and `bars` when part of the layer shows no image.
"""
import json, os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import user_texture_cover as base

LAYER = base.LAYER
CELLS = ['string wide', 'keepaspect false wide', 'keepaspect true wide', 'keepaspect true tall', 'keepaspect true square',
         'reference 1000x1000', 'reference 5000x2000', 'instance keepaspect true wide']


def entry(which, keep):
    return {"name": "tex_" + which, "keepaspect": keep} if keep is not None else "tex_" + which


SPEC = [  # (image, material entry, instance extras)
    ('wide', None, {}), ('wide', False, {}), ('wide', True, {}), ('tall', True, {}), ('square', True, {}),
    ('wide', None, {"usertexturereference": {"width": 1000, "height": 1000}}),
    ('wide', None, {"usertexturereference": {"width": 5000, "height": 2000}}),
    ('wide', 'instance', {})]


def centre(i):
    return 300 + (i % 4) * 440, 780 - (i // 4) * 420


def make(root):
    out, preset = root + '/9000021', root + '/9000022'
    os.makedirs(preset + '/files', exist_ok=True)
    for d in ('models', 'materials'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    properties, values = {}, {}
    for name, size in base.IMAGES.items():
        base.grid_image(size).save('%s/files/%s.png' % (preset, name))
        properties['tex_' + name] = {"type": "scenetexture", "value": "", "text": name, "index": len(properties) + 1,
                                     "order": len(properties) + 1}
        values['tex_' + name] = "files/%s.png" % name
    json.dump({"file": "scene.json", "type": "scene", "title": "user texture flags", "general": {"properties": properties}},
              open(out + '/project.json', 'w'), indent=1)
    json.dump({"title": "user texture flags preset", "dependency": "9000021", "contentrating": "Everyone", "tags": [],
               "visibility": "private", "preset": values}, open(preset + '/project.json', 'w'), indent=1)
    files = ['scene.json']
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080", "origin": "960 540 0",
                "color": "0 0 0", "alpha": 1.0, "visible": True}]
    for i, (image, keep, extra) in enumerate(SPEC):
        model, material = 'models/flag_%d.json' % i, 'materials/flag_%d.json' % i
        entry_value = entry(image, keep) if keep != 'instance' else "tex_" + image
        json.dump({"instanced": True, "material": material, "solidlayer": True}, open(out + '/' + model, 'w'))
        json.dump({"passes": [{"shader": "genericimage2", "blending": "translucent", "cullmode": "nocull",
                               "depthtest": "disabled", "depthwrite": "disabled", "combos": {"version": 2},
                               "textures": ["util/white"], "usertextures": [entry_value]}]},
                  open(out + '/' + material, 'w'))
        files += [model, material]
        x, y = centre(i)
        instance = {"id": 100 + i, "textures": ["util/white"],
                    "usertextures": [entry(image, True)] if keep == 'instance' else ["tex_" + image]}
        instance.update(extra)
        objects.append({"id": 10 + i, "name": "c%d" % i, "image": model, "size": "%d %d" % LAYER, "origin": "%d %d 0" % (x, y),
                        "color": "1 1 1", "alpha": 1.0, "visible": True, "instance": instance})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)
    base.pack(out, files)


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    kx, ky = width / 1920.0, height / 1080.0
    for i, label in enumerate(CELLS):
        cx, cy = centre(i)
        cols, rows, bars, total = [], [], 0, 0
        for fx in np.linspace(-0.47, 0.47, 25):
            for fy in np.linspace(-0.47, 0.47, 13):
                px, py = int((cx + fx * LAYER[0]) * kx), int((1080 - (cy + fy * LAYER[1])) * ky)
                r, g, b = pixels[py, px]
                total += 1
                if abs(b - 90) > 12:
                    bars += 1
                    continue
                c, rw = int(round((r - 15) / 25)), int(round((g - 15) / 25))
                if 0 <= c <= 9 and 0 <= rw <= 9:
                    cols.append(c)
                    rows.append(rw)
        if not cols:
            print('%-28s nothing readable' % label)
        else:
            print('%-28s columns %d..%d rows %d..%d  %s' % (label, min(cols), max(cols), min(rows), max(rows),
                                                          'bars %d%%' % (100 * bars // total) if bars else ''))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

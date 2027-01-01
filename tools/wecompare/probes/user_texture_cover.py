#!/usr/bin/env python3
"""How a user texture (a `scenetexture` property bound through an object's `instance.usertextures`) fits the layer, in live
Wallpaper Engine and in this engine, for a solid layer and for an ordinary image object.

    user_texture_cover.py make <root>                writes <root>/9000011 (the scene) and <root>/9000012 (a preset of it
                                                     that supplies the three test images, which is how WE loads user
                                                     files; a plain default of the property is not loaded in folder mode)
    user_texture_cover.py read <png> [--we]          prints which part of each image every layer shows
    open <root>/9000012/project.json (WE) or the id 9000012 in LWE_WORKSHOP_DIR=<root> (this engine)

The test images are grids of coloured cells (red = column, green = row, 10x10 cells), so any crop shows up as the
range of cells that are visible. Cells of the scene (layer 440x220 each, 4 columns): solid layer with a wide (5000x2000),
a tall (1000x2000) and a square image, then the first two on an ordinary image object (a `genericimage2` material), the wide one
in the second slot of a material (it crops nothing), then the wide one on a solid layer and an image object whose model is NOT `"instanced": true`, then a wide and a tall one named by the
`usertextures` of an ordinary image's own material, and the same with a puppet (a quad over the whole layer, compiled by the real
compiler).
Expected for "cover": wide shows columns 1..8 of 10 (the middle 48 %), tall shows rows 3..6, square rows 2..7.
"""
import json, os, struct, subprocess, sys
import numpy as np
from PIL import Image

IMAGES = {'wide': (5000, 2000), 'tall': (1000, 2000), 'square': (1500, 1500)}
LAYER = (440, 220)
CELLS = [('solid', 'wide'), ('solid', 'tall'), ('solid', 'square'), ('image', 'wide'), ('image', 'tall'),
         ('second', 'wide'), ('plainsolid', 'wide'), ('plainimage', 'wide'),
         ('material', 'wide'), ('material', 'tall'), ('puppet', 'wide'), ('puppet', 'tall')]


def centre(i):
    return 250 + (i % 4) * 470, 930 - (i // 4) * 330


def grid_image(size):
    w, h = size
    columns = np.minimum((np.arange(w) * 10) // w, 9)
    rows = np.minimum((np.arange(h) * 10) // h, 9)
    pixels = np.zeros((h, w, 3), np.uint8)
    pixels[:, :, 0] = (columns[None, :] * 25 + 15).astype(np.uint8)
    pixels[:, :, 1] = (rows[:, None] * 25 + 15).astype(np.uint8)
    pixels[:, :, 2] = 90
    return Image.fromarray(pixels)


def pack(directory, names):
    """scene.pkg of the given files (WE wants a scene.pkg for the scene a preset depends on)"""
    entries = [(n.encode(), open(directory + '/' + n, 'rb').read()) for n in names]
    out = bytearray(struct.pack('<I', 8) + b'PKGV0023' + struct.pack('<I', len(entries)))
    offset = 0
    for name, data in entries:
        out += struct.pack('<I', len(name)) + name + struct.pack('<II', offset, len(data))
        offset += len(data)
    for _, data in entries:
        out += data
    open(directory + '/scene.pkg', 'wb').write(out)


def compile_parts(out):
    w, h = LAYER
    Image.new('RGBA', LAYER, (90, 90, 90, 255)).save(out + '/materials/probe_base.png')
    grid_image(LAYER).convert('RGBA').save(out + '/materials/probe_grid.png')
    compile_sh = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'wine', 'we_compile.sh')
    for name in ('probe_base', 'probe_grid'):
        json.dump({"format": "rgba8888"}, open('%s/materials/%s.tex-json' % (out, name), 'w'))
        subprocess.run([compile_sh, 'tex', '%s/materials/%s.png' % (out, name), '%s/materials/%s.tex' % (out, name),
                        '%s/materials/%s.tex-json' % (out, name)], check=True, capture_output=True)
    corners = [('%d %d 0' % (x * w // 2, y * h // 2), '%d %d' % (x > 0, y > 0)) for y in (-1, 1) for x in (-1, 1)]
    quad = [{'id': i, 'position': p, 'offset': '0 0 0', 'uvs': u, 'indices': '0 0 0 0', 'weights': '1 0 0 0'}
            for i, (p, u) in enumerate(corners)]
    for which in ('wide', 'tall'):
        name = 'probe_puppet_' + which
        source = '%s/models/%s_source.json' % (out, name)
        json.dump({'version': 'PUED0003', 'puppet': {
            'texture': 'materials/probe_base', 'material': name, 'bones': [{'name': 'root', 'origin': '0 0 0', 'angles': '0 0 0', 'parent': -1}],
            'vertices': quad, 'faces': [[0, 1, 2], [1, 3, 2]], 'facepriorities': [0, 0]}}, open(source, 'w'))
        done = subprocess.run([compile_sh, 'mdl', source, '%s/models/%s.mdl' % (out, name)], capture_output=True, text=True)
        if not os.path.exists('%s/models/%s.mdl' % (out, name)):
            sys.exit('puppet not compiled: ' + done.stdout + done.stderr)


def make(root):
    out, preset = root + '/9000011', root + '/9000012'
    os.makedirs(preset + '/files', exist_ok=True)
    os.makedirs(out + '/models', exist_ok=True)
    os.makedirs(out + '/materials', exist_ok=True)
    properties, values = {}, {}
    for name, size in IMAGES.items():
        grid_image(size).save('%s/files/%s.png' % (preset, name))
        properties["tex_" + name] = {"type": "scenetexture", "value": "", "text": name, "index": len(properties) + 1, "order": len(properties) + 1}
        values['tex_' + name] = "files/%s.png" % name
    json.dump({"file": "scene.json", "type": "scene", "title": "user texture cover",
               "general": {"properties": properties}}, open(out + '/project.json', 'w'), indent=1)
    json.dump({"title": "user texture cover preset", "dependency": "9000011", "contentrating": "Everyone", "tags": [],
               "visibility": "private", "preset": values}, open(preset + '/project.json', 'w'), indent=1)
    # WE only applies an object's `instance` (textures, usertextures) to a model that says "instanced": true
    json.dump({"instanced": True, "material": "materials/probe_image.json", "autosize": False},
              open(out + '/models/probe_image.json', 'w'))
    json.dump({"instanced": True, "material": "materials/probe_image.json", "solidlayer": True},
              open(out + '/models/probe_solid.json', 'w'))
    json.dump({"material": "materials/probe_image.json", "autosize": False}, open(out + '/models/probe_plain.json', 'w'))
    json.dump({"passes": [{"shader": "genericimage2", "blending": "translucent", "cullmode": "nocull",
                           "depthtest": "disabled", "depthwrite": "disabled", "combos": {"version": 2},
                           "textures": ["util/white"]}]},
              open(out + '/materials/probe_image.json', 'w'))
    for which in ('wide', 'tall'):
        for kind in ('material', 'puppet', 'second'):
            name = 'probe_%s_%s' % (kind, which)
            own = {"textures": ["probe_grid"], "usertextures": [None, "tex_" + which]} if kind == 'second' else \
                {"textures": ["probe_base"], "usertextures": ["tex_" + which]}
            json.dump({"passes": [{"shader": "genericimage2", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                                   "depthwrite": "disabled", "combos": {"VERSION": 2}, **own}]}, open('%s/materials/%s.json' % (out, name), 'w'))
            model = {"material": "materials/%s.json" % name, "width": LAYER[0], "height": LAYER[1]}
            if kind == 'puppet':
                model["puppet"] = "models/%s.mdl" % name
            json.dump(model, open('%s/models/%s.json' % (out, name), 'w'))
    compile_parts(out)
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True}]
    for i, (kind, which) in enumerate(CELLS):
        x, y = centre(i)
        model = {'solid': "models/probe_solid.json", 'image': "models/probe_image.json",
                 'plainsolid': "models/util/solidlayer.json", 'plainimage': "models/probe_plain.json",
                 'material': "models/probe_material_%s.json" % which, 'puppet': "models/probe_puppet_%s.json" % which,
                 'second': "models/probe_second_%s.json" % which}[kind]
        instance = {"id": 100 + i, "textures": ["util/white"], "usertextures": ["tex_" + which]}
        objects.append({"id": 10 + i, "name": "%s_%s" % (kind, which), "image": model, "size": "%d %d" % LAYER,
                        "origin": "%d %d 0" % (x, y), "color": "1 1 1", "alpha": 1.0, "visible": True,
                        **({} if kind in ('material', 'puppet', 'second') else {"instance": instance})})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)
    pack(out, ['scene.json', 'models/probe_image.json', 'models/probe_solid.json', 'models/probe_plain.json',
               'materials/probe_image.json', 'materials/probe_base.tex', 'materials/probe_grid.tex']
         + ['%s/probe_%s_%s.json' % (d, k, w) for d in ('models', 'materials') for k in ('material', 'puppet', 'second') for w in ('wide', 'tall')]
         + ['models/probe_puppet_%s.mdl' % w for w in ('wide', 'tall')])


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    kx, ky = width / 1920.0, height / 1080.0
    for i, (kind, which) in enumerate(CELLS):
        cx, cy = centre(i)
        seen_columns, seen_rows, checks = [], [], 0
        mapped = {}
        for fx in np.linspace(-0.47, 0.47, 25):
            for fy in np.linspace(-0.47, 0.47, 13):
                px = int((cx + fx * LAYER[0]) * kx)
                py = int((1080 - (cy + fy * LAYER[1])) * ky)
                r, g, b = pixels[py, px]
                if abs(b - 90) > 12:
                    continue
                col, row = int(round((r - 15) / 25)), int(round((g - 15) / 25))
                if 0 <= col <= 9 and 0 <= row <= 9:
                    seen_columns.append(col)
                    seen_rows.append(row)
                    checks += 1
        if not checks:
            print('%-14s nothing readable' % ('%s %s' % (kind, which)))
            continue
        print('%-14s columns %d..%d  rows %d..%d  (%d samples)' % ('%s %s' % (kind, which), min(seen_columns),
                                                               max(seen_columns), min(seen_rows), max(seen_rows), checks))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

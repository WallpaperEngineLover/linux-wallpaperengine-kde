#!/usr/bin/env python3
"""Particle files with more than one renderer: which of them draw, in what order, and whose rope settings count.

    particle_renderers.py make <outdir>
    particle_renderers.py read <frame> [<frame> ...]

One steady stream to the right per cell. `read` prints each cell's lit pixels and brightness for the frames side by side.
Rendered like the other probes (render_we.py for the original, render_ours.sh for this engine).
"""
import json
import os
import sys

TRAIL = {"name": "ropetrail", "length": 1, "segments": 6}
FIXED = {"name": "sprite", "orientation": "fixed", "axis": "0.8 0 0.6"}
CELLS = [
    ("sprite, ropetrail", [{"name": "sprite"}, TRAIL]),
    ("ropetrail, sprite", [TRAIL, {"name": "sprite"}]),
    ("spritetrail, sprite", [{"name": "spritetrail", "length": 0.6, "maxlength": 100}, {"name": "sprite"}]),
    ("spritetrail, rope", [{"name": "spritetrail", "length": 0.6, "maxlength": 100}, {"name": "rope"}]),
    ("rope, sprite", [{"name": "rope"}, {"name": "sprite"}]),
    ("two ropetrails", [TRAIL, {"name": "ropetrail", "length": 0.3, "segments": 3}]),
    ("two ropetrails back", [{"name": "ropetrail", "length": 0.3, "segments": 3}, TRAIL]),
    ("rope, ropetrail", [{"name": "rope"}, TRAIL]),
    ("turned sprite, sprite", [FIXED, {"name": "sprite"}]),
    ("two spritetrails", [{"name": "spritetrail", "length": 0.3, "maxlength": 100}, {"name": "spritetrail", "length": 0.9, "maxlength": 100}]),
    ("unknown, sprite", [{"name": "nothing"}, {"name": "sprite"}]),
    ("unknown", [{"name": "nothing"}]),
    ("empty list", []),
    ("no list", None),
    ("sprite", [{"name": "sprite"}]),
    ("ropetrail", [TRAIL]),
]
COLUMNS, WIDTH, HEIGHT = 4, 1920, 1080


def make(out):
    os.makedirs(out + '/particles', exist_ok=True)
    os.makedirs(out + '/materials/particle', exist_ok=True)
    write = lambda path, data: json.dump(data, open(os.path.join(out, path), 'w'), indent=1)
    write('project.json', {"file": "scene.json", "type": "scene", "title": "particle renderers", "general": {"properties": {}}})
    write('materials/particle/dot.json', {"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                                                      "depthwrite": "disabled", "shader": "genericparticle", "textures": ["particle/halo"]}]})
    objects = []
    rows = -(-len(CELLS) // COLUMNS)
    for i, (_, renderers) in enumerate(CELLS):
        x = (i % COLUMNS + 0.5) * WIDTH / COLUMNS - 150
        y = HEIGHT - (i // COLUMNS + 0.5) * HEIGHT / rows
        fix = lambda name, value: {"name": name, "min": value, "max": value}
        data = {"emitter": [{"name": "boxrandom", "id": 1, "rate": 2, "distancemin": "0 0 0", "distancemax": "0 0 0"}],
                "initializer": [fix("lifetimerandom", 3), fix("sizerandom", 50), fix("colorrandom", "60 120 200"), fix("alpharandom", 0.6),
                                fix("velocityrandom", "100 0 0")],
                "operator": [{"name": "movement"}], "material": "materials/particle/dot.json", "maxcount": 100, "starttime": 0}
        if renderers is not None:
            data["renderer"] = [dict(entry, id=k + 1) for k, entry in enumerate(renderers)]
        write('particles/p%d.json' % i, data)
        objects.append({"id": 200 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": "%d %d 0" % (x, y),
                        "scale": "1 1 1", "angles": "0 0 0", "visible": True})
    write('scene.json', {"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                         "general": {"orthogonalprojection": {"width": WIDTH, "height": HEIGHT}, "clearcolor": "0 0 0", "bloom": False,
                                     "cameraparallax": False}, "objects": objects})


def read(frames):
    from PIL import Image
    pictures = [Image.open(path).convert('L') for path in frames]
    rows = -(-len(CELLS) // COLUMNS)
    for i, (label, _) in enumerate(CELLS):
        line = '%-24s' % label
        for picture in pictures:
            w, h = picture.width / COLUMNS, picture.height / rows
            box = tuple(round(v) for v in (i % COLUMNS * w, i // COLUMNS * h, (i % COLUMNS + 1) * w, (i // COLUMNS + 1) * h))
            levels = list(picture.crop(box).getdata())
            line += '  lit %6d  sum %8d' % (sum(v > 12 for v in levels), sum(levels))
        print(line)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2:])
    else:
        sys.exit(__doc__)

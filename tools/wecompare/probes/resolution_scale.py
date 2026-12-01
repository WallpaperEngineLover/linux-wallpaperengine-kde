#!/usr/bin/env python3
"""WE's resolution setting (general.resolution full / half / quarter, wallpaper64 2.8.42 `sub_14017E6F0`) in live Wallpaper
Engine and in this engine (`--resolution`).

    resolution_scale.py make <outdir> [width height]   writes the scene (default 1920x1080)
    resolution_scale.py compare <we full> <we reduced> <ours full> <ours reduced>   mean difference per tile

Four tiles of the same high detail texture (assets `pattern/voronoi`), each with an effect whose result depends on the
buffer's resolution (blur_precise, blur, edgedetection, chromaticaberration). With the setting on, WE renders the layers'
buffers at half the width and height (quarter: always; half: only a fixed size scene more than 3.9 times the output's
area, which is why `make` takes a size), so the tiles come out softer.

The WE side needs `general.user.resolution` of both users in the rig's config.json (`we28/config.json`, keys `$USER` and
`steamuser`) set to full, half or quarter before `render_we.py <dir>`; this engine takes `--resolution`. `compare` prints
how far each engine's reduced frame is from its own full frame and how far the two engines are from each other with and
without the setting.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

TILES = [(480, 780, 'blur_precise', 'effects/blurprecise/effect.json'),
         (1440, 780, 'blur', 'effects/blur/effect.json'),
         (480, 330, 'edgedetection', 'effects/edgedetection/effect.json'),
         (1440, 330, 'chromaticaberration', 'effects/chromaticaberration/effect.json')]


def make(out, width=1920, height=1080):
    for d in ('materials', 'models'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "resolution scale", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    json.dump({"passes": [{"shader": "genericimage2", "blending": "normal", "cullmode": "nocull",
                           "depthtest": "disabled", "depthwrite": "disabled", "textures": ["pattern/voronoi"]}]},
              open(out + '/materials/voronoi.json', 'w'), indent=1)
    json.dump({"material": "materials/voronoi.json", "autosize": False}, open(out + '/models/voronoi.json', 'w'))
    sx, sy = width / 1920.0, height / 1080.0
    objects = [{"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "%d %d" % (width, height),
                "origin": "%d %d 0" % (width / 2, height / 2), "color": "0.1 0.1 0.1", "alpha": 1.0, "visible": True}]
    for i, (x, y, name, effect) in enumerate(TILES):
        objects.append({"id": 10 + i, "name": name, "image": "models/voronoi.json", "size": "%d %d" % (400 * sx, 400 * sy),
                        "origin": "%d %d 0" % (x * sx, y * sy), "color": "1 1 1", "alpha": 1.0, "visible": True,
                        "effects": [{"file": effect, "id": 100 + i, "name": name, "visible": True,
                                     "passes": [{}]}]})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": width, "height": height}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False}, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


def tile(path, i, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    x, y = TILES[i][:2]
    cx, cy = int(x / 1920.0 * width), int((1080 - y) / 1080.0 * height)
    rx, ry = int(160 / 1920.0 * width), int(160 / 1080.0 * height)
    return pixels[cy - ry:cy + ry, cx - rx:cx + rx]


def resample(block, shape):
    return np.asarray(Image.fromarray(block.astype(np.uint8)).resize((shape[1], shape[0]), Image.BILINEAR)).astype(np.float32)


def compare(we_full, we_reduced, ours_full, ours_reduced):
    print('%-22s %10s %10s %12s %12s' % ('tile', 'WE f/r', 'ours f/r', 'f: WE-ours', 'r: WE-ours'))
    for i, (_, _, name, _) in enumerate(TILES):
        a, b = tile(we_full, i, True), tile(we_reduced, i, True)
        c, d = tile(ours_full, i, False), tile(ours_reduced, i, False)
        c, d = resample(c, a.shape), resample(d, a.shape)
        print('%-22s %10.2f %10.2f %12.2f %12.2f' % (name, np.abs(a - b).mean(), np.abs(c - d).mean(),
                                                    np.abs(a - c).mean(), np.abs(b - d).mean()))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], *(int(v) for v in sys.argv[3:5]))
    elif len(sys.argv) == 6 and sys.argv[1] == 'compare':
        compare(*sys.argv[2:])
    else:
        sys.exit(__doc__)

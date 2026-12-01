#!/usr/bin/env python3
"""An image layer whose texture carries the animated flag (and a sprite sheet table) but whose material has no SPRITESHEET combo
(1302449230: a 3840x2160 photo in a 4096x4096 texture, flag 4, ten 64x64 frames of frame time 0, material genericimage2 without combos).

    animated_no_sheet.py make <outdir> [--combo | --auto]
    animated_no_sheet.py read <png>

A 150x90 image (left half red, right half blue) in a 256x128 texture, drawn 4x at the centre of a 1920x1080 scene. Live WE 2.8.42 under
Wine draws the whole image, also with a frame time of 1 in the table (result 2026-11-19): the frame table only matters through the
SPRITESHEET combo. With --combo the material turns it on and the layer shows the first frame instead (the 64x64 tile: all red). With --auto the scene's
projection is `{"auto": true}` and the layer is 150x90 at the 75,45 corner: WE makes the first image layer's size the canvas (sub_14018B2C0),
so the window shows the whole image (red left half, blue right half) instead of a 150x90 patch in the corner.
"""
import json
import os
import struct
import sys

import numpy as np
from PIL import Image

TEX_W, TEX_H, IMG_W, IMG_H = 256, 128, 150, 90


def tex_bytes():
    pixels = np.zeros((TEX_H, TEX_W, 4), np.uint8)
    pixels[:IMG_H, :IMG_W // 2] = (255, 0, 0, 255)
    pixels[:IMG_H, IMG_W // 2:IMG_W] = (0, 0, 255, 255)
    data = pixels.tobytes()
    out = b'TEXV0005\0TEXI0001\0'
    out += struct.pack('<7i', 0, 2 | 4, TEX_W, TEX_H, IMG_W, IMG_H, 0)
    out += b'TEXB0002\0' + struct.pack('<ii', 1, 1) + struct.pack('<iiiii', TEX_W, TEX_H, 0, len(data), len(data)) + data
    out += b'TEXS0002\0' + struct.pack('<i', 4)
    for index in range(4):
        out += struct.pack('<ifffffff', 0, 1.0, 64.0 * index, 0.0, 64.0, 0.0, 0.0, 64.0)
    return out


def make(out, combo, auto=False):
    for folder in ('models', 'materials'):
        os.makedirs(os.path.join(out, folder), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "animated no sheet", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"autosize": True, "material": "materials/pic.json"}, open(out + '/models/pic.json', 'w'))
    pass_ = {"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled", "shader": "genericimage2",
             "textures": ["pic"]}
    if combo:
        pass_["combos"] = {"spritesheet": 1}
    json.dump({"passes": [pass_]}, open(out + '/materials/pic.json', 'w'))
    open(out + '/materials/pic.tex', 'wb').write(tex_bytes())
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"auto": True} if auto else {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": [{"id": 1, "name": "pic", "image": "models/pic.json", "origin": "75 45 0" if auto else "960 540 0",
                            "size": "150 90", "scale": "1 1 1" if auto else "4 4 1", "visible": True}]},
              open(out + '/scene.json', 'w'), indent=1)


def read(path):
    img = np.asarray(Image.open(path).convert('RGB'))
    h, w = img.shape[:2]
    for label, (x, y) in (('upper left of the layer', (700, 700)), ('lower right of the layer', (1210, 400))):
        px = img[int((1080 - y) / 1080 * h), int(x / 1920 * w)]
        print('%-26s %s' % (label, tuple(int(v) for v in px)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], '--combo' in sys.argv, '--auto' in sys.argv)
    elif len(sys.argv) == 3 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        sys.exit(__doc__)

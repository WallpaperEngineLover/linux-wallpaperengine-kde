#!/usr/bin/env python3
"""How live Wallpaper Engine layers presets: the config.json `general.wpresets` format, and what a user preset that
leaves out Wallpaper Engine's own settings (wec_*, wcc_*, alignmentfliph) does to a workshop preset's values.

    preset_layers.py make <root>                  writes <root>/9000001 (a scene with a `tint` colour property drawn on a
                                                  solid block) and <root>/9000002 (a workshop style preset of it: tint
                                                  0.5 gray, wec_e on, wec_brs 60 = brightness x1.44) and <root>/9000003 (a
                                                  preset with a LUT filter and the horizontal flip; the scene has a marker
                                                  block at the left)
    preset_layers.py config <config.json> <root> [spelling]   adds saved presets to the profile's general.wpresets, for the
                                                  items and the path spellings WE might key them by (all of them, or one
                                                  of zfwd zback unix dir scene zscene; back the file up first)
    preset_layers.py read <png> [--we]            prints the block's colour

The saved presets (name -> what is in the entry):
  nested   {"name", "properties": {"tint": "0.25 0.25 0.25"}}              (what WE's reader sub_140063F00 looks for)
  flat     {"name", "tint": "0.25 0.25 0.25"}                              (what the engine read until 2026-11-11)
  keep     nested, tint only: wec_* left out
  explicit nested, tint plus wec_e false, wec_brs 50 (neutral)
  adjkeep  nested, tint only (on 9000003: the LUT filter and flip stay?)
  adjreset nested, tint plus wcc_v "" and alignmentfliph false
Run: WE_EXTRA_ARGS="-preset <name>" render_we.py <root>/9000002/project.json   (REFS=<dir> keeps the runs apart)
"""
import json, os, sys
import numpy as np
from PIL import Image

BASE, PRESET, ADJUST = '9000001', '9000002', '9000003'
SPELLINGS = ['zfwd', 'zback', 'unix', 'dir', 'scene', 'zscene']


def make(root):
    base = '%s/%s' % (root, BASE)
    os.makedirs(base, exist_ok=True)
    os.makedirs('%s/%s' % (root, PRESET), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "preset layers base",
               "general": {"properties": {"tint": {"type": "color", "value": "0.2 0.4 0.6", "text": "tint", "order": 1}}}},
              open(base + '/project.json', 'w'), indent=1)
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0",
                           "bloom": False, "cameraparallax": False},
               "objects": [
                   {"id": 1, "name": "bg", "image": "models/util/solidlayer.json", "size": "1920 1080",
                    "origin": "960 540 0", "color": "0 0 0", "alpha": 1.0, "visible": True},
                   {"id": 2, "name": "block", "image": "models/util/solidlayer.json", "size": "600 600",
                    "origin": "960 540 0", "alpha": 1.0, "visible": True,
                    "color": {"user": "tint", "value": "0.2 0.4 0.6"}},
                   {"id": 3, "name": "marker", "image": "models/util/solidlayer.json", "size": "100 100",
                    "origin": "300 540 0", "color": "1 1 1", "alpha": 1.0, "visible": True}]},
              open(base + '/scene.json', 'w'), indent=1)
    os.makedirs('%s/%s' % (root, ADJUST), exist_ok=True)
    json.dump({"title": "preset layers adjustments", "dependency": BASE, "contentrating": "Everyone", "tags": [],
               "visibility": "private",
               "preset": {"tint": "0.5 0.5 0.5", "wcc_v": "desperado", "wcc_amt": 100, "alignmentfliph": True}},
              open('%s/%s/project.json' % (root, ADJUST), 'w'), indent=1)
    json.dump({"title": "preset layers preset", "dependency": BASE, "contentrating": "Everyone", "tags": [],
               "visibility": "private",
               "preset": {"tint": "0.5 0.5 0.5", "wec_e": True, "wec_brs": 60, "wec_con": 50, "wec_sa": 50,
                          "wec_hue": 50, "alignmentfliph": False}},
              open('%s/%s/project.json' % (root, PRESET), 'w'), indent=1)


def entries():
    return [{"name": "nested", "properties": {"tint": "0.25 0.25 0.25"}},
            {"name": "flat", "tint": "0.25 0.25 0.25"},
            {"name": "keep", "properties": {"tint": "0.25 0.25 0.25"}},
            {"name": "explicit", "properties": {"tint": "0.25 0.25 0.25", "wec_e": False, "wec_brs": 50}},
            {"name": "adjkeep", "properties": {"tint": "0.25 0.25 0.25"}},
            {"name": "adjreset", "properties": {"tint": "0.25 0.25 0.25", "wcc_v": "", "alignmentfliph": False}}]


def spellings(project):
    scene = os.path.dirname(project) + '/scene.json'
    return {'zfwd': 'Z:' + project, 'zback': 'Z:' + project.replace('/', '\\'), 'unix': project,
            'dir': os.path.dirname(project), 'scene': scene, 'zscene': 'Z:' + scene}


def add_config(path, root, only=None):
    config = json.load(open(path))
    profile = next(k for k, v in config.items() if isinstance(v, dict) and 'general' in v and k != 'steamuser')
    general = config[profile]['general']
    presets = general['wpresets'] = {}
    for item in (BASE, PRESET, ADJUST):
        for name, spelling in spellings('%s/%s/project.json' % (root, item)).items():
            if only is None or only == name:
                presets[spelling] = {"presets": entries()}
    json.dump(config, open(path, 'w'), indent='\t')
    print('profile', profile, 'keys', len(presets))


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    patch = pixels[height // 2 - 20:height // 2 + 20, width // 2 - 20:width // 2 + 20].reshape(-1, 3).mean(axis=0) / 255
    row = pixels[height // 2 - 5:height // 2 + 5]
    marker = 'marker ?'
    for name, x in (('left', 300), ('right', 1620)):
        px = int(x * width / 1920)
        if row[:, px - 4:px + 5].mean() > 0.9 * 255 and name == 'left':
            marker = 'marker left'
        elif row[:, px - 4:px + 5].mean() > 0.5 * 255 and name == 'right':
            marker = 'marker right'
    print('block rgb %.3f %.3f %.3f  %s' % (*patch, marker))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'config':
        add_config(sys.argv[2], sys.argv[3], sys.argv[4] if len(sys.argv) > 4 else None)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    else:
        sys.exit(__doc__)

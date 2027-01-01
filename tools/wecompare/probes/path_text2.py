#!/usr/bin/env python3
"""WE 2.9 path deformation corner cases of text and image layers, for live WE 2.9 (WE_INSTALL=we29) and this engine:
a text in mode 3 whose pathdeformsource names no object (and an anchor), a text in the image modes (2 revealed, 0
fitted with an opacity effect) drawn as a ribbon, path text with an opaque background drawn directly and through its
buffer, a script that sets pathdeformprogress / pathdeformalign / pathdeformmode, and an image with pathdeform on but
no path object. `read` prints the mean difference per case.

    path_text2.py make <outdir>
    path_text2.py read <we frame> <ours png>
"""
import json
import os
import shutil
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
WAVE = [(0, 0), (150, 120), (300, 0), (450, 120)]
TEXT = "Wallpaper Engine on a path"
SCRIPT = ("'use strict';\nexport function update(value) {\n  let r = '';\n"
          "  try { thisLayer.pathdeformprogress = 0.7; r += 'p '; } catch (e) { r += 'P:' + e.message + ' '; }\n"
          "  try { thisLayer.pathdeformalign = false; r += 'a '; } catch (e) { r += 'A:' + e.message + ' '; }\n"
          "  return r + thisLayer.pathdeformprogress + ' ' + thisLayer.pathdeformalign + ' ' + thisLayer.pathdeformmode;\n}")
# id, path origin (None: no path object), text origin, text settings
CASES = [
    (70, None, (320, 800), dict(pathdeformmode=3, pathdeformsource=999, anchor="topleft")),
    (71, (740, 760), None, dict(pathdeformmode=2, pathdeformprogress=0.6)),
    (72, (1380, 760), None, dict(pathdeformmode=0, pathdeformprogress=0.5, pathdeformlength=300, effects=[
        {"file": "effects/opacity/effect.json", "id": 901, "name": "", "passes": [{"constantshadervalues": {"alpha": 0.6}}]}])),
    (73, (100, 230), None, dict(pathdeformmode=3, opaquebackground=True, backgroundcolor="0.2 0.3 0.8")),
    (74, (740, 230), None, dict(pathdeformmode=3, opaquebackground=True, backgroundcolor="0.2 0.3 0.8", effects=[
        {"file": "effects/opacity/effect.json", "id": 902, "name": "", "passes": [{"constantshadervalues": {"alpha": 0.8}}]}])),
    (75, (1380, 230), None, dict(pathdeformmode=3, pathdeformprogress=0.0)),
]
REGIONS = {'70 no path': (0, 0, 640, 529), '71 ribbon reveal': (640, 0, 1280, 529), '72 ribbon effect': (1280, 0, 1920, 529),
           '73 background': (0, 529, 640, 1058), '74 bg + effect': (640, 529, 1280, 1058),
           '75 script': (1280, 529, 1920, 1058)}


def make(out):
    os.system('%s %s/material_blending.py make %s --no-tiles' % (sys.executable, HERE, out))
    scene = json.load(open(out + '/scene.json'))
    background = scene['objects'][0]
    background['color'] = '0.15 0.15 0.15'
    material = json.load(open(out + '/materials/centurion 1080p.json'))
    material['passes'][0]['shader'] = 'genericimage4'
    json.dump(material, open(out + '/materials/deform.json', 'w'))
    json.dump({"autosize": False, "material": "materials/deform.json"}, open(out + '/models/deform.json', 'w'))
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    os.makedirs(out + '/fonts', exist_ok=True)
    shutil.copy(assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    objects = [background]
    for pid, path_at, text_at, settings in CASES:
        if path_at is not None:
            objects.append({"id": pid, "name": "p%d" % pid, "origin": "0 0 0", "visible": True,
                            "path": {"closed": False, "points": [{"position": "%g %g 0" % (x + path_at[0], y + path_at[1]),
                                                                  "mode": 0} for x, y in WAVE]}})
        origin = "%g %g 0" % text_at if text_at else "0 0 0"
        text = {"id": pid + 100, "name": "t%d" % pid, "origin": origin, "visible": True, "text": TEXT,
                "font": "fonts/mono.ttf", "pointsize": 18.0, "color": "1 0.9 0.3", "horizontalalign": "center",
                "verticalalign": "center", "padding": "16 16", "size": "400 100", "pathdeform": True,
                "pathdeformsource": pid}
        text.update(settings)
        if pid == 75:
            text['text'] = {"script": SCRIPT, "value": TEXT}
            plain = dict(text, id=176, name='t76', origin='1500 120 0', pathdeform=False,
                         text={"script": "'use strict';\nexport function update(value) { return 'hello ' + typeof thisLayer.pathdeformprogress; }", "value": "-"})
            objects.append(plain)
        objects.append(text)
    # an image with pathdeform on and no path object: WE draws nothing
    objects.append({"id": 300, "name": "nopath", "image": "models/deform.json", "origin": "320 380 0", "size": "300 120",
                    "visible": True, "pathdeform": True, "pathdeformsource": 998})
    scene['objects'] = objects
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)
    project = json.load(open(out + '/project.json'))
    project['title'] = 'path text 2'
    json.dump(project, open(out + '/project.json', 'w'))


def read(we_path, ours_path):
    we = np.asarray(Image.open(we_path).convert('RGB').crop((4, 30, 1924, 1088))).astype(float)
    ours = np.asarray(Image.open(ours_path).convert('RGB').resize((1920, 1058))).astype(float)
    d = np.abs(we - ours).max(axis=2)
    print('whole mean %.2f' % np.abs(we - ours).mean())
    for name, (x0, y0, x1, y1) in REGIONS.items():
        region = d[y0:y1, x0:x1]
        lit_we = (we[y0:y1, x0:x1].max(axis=2) > 64).sum()
        lit_ours = (ours[y0:y1, x0:x1].max(axis=2) > 64).sum()
        print('%-17s mean %.2f  >48: %6d  lit we %6d ours %6d' % (name, region.mean(), (region > 48).sum(), lit_we, lit_ours))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

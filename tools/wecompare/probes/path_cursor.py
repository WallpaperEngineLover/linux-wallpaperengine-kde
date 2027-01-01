#!/usr/bin/env python3
"""Where the cursor hits path deformed layers (WE 2.9 tests the ribbon, only its revealed part, and reports uv * size as the
local position), in live WE 2.9 and in this engine.

    path_cursor.py make <outdir>          writes the scene
    path_cursor.py plan we|ours           the pointer plan: `wine/we_cursor.sh`'s argument (WE_INSTALL=we29), or ours'
                                          LWE_HEADLESS_CURSOR_PATH

Each layer's script counts its clicks and writes the last local position into the text line with the layer's name:
  reveal  image on a curved path, mode 2, half revealed      ribbon  image fitted to the middle of a straight path
  text0   text, mode 0 (a ribbon)                            text3   text, mode 3 (glyph by glyph)
"""
import json
import os
import shutil
import sys

ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
SCRIPT = """'use strict';
let count = 0;
export function update(value) { return value; }
export function cursorClick(e) {
  count++;
  const l = e.localPosition;
  thisScene.getLayer('line_%s').text = '%s n=' + count + ' ' + [l.x, l.y, l.z].map(v => v.toFixed(1)).join(' ');
}
"""
CURVE = [(0, 0), (200, 150), (400, 0), (600, 150)]
LINE = [(0, 0), (600, 0)]
CLICKS = [(100, 20),     # the undeformed layers' place
          (900, 950),    # reveal: the first bend
          (1100, 800),   # reveal: past the revealed part
          (1430, 915),   # ribbon
          (1290, 900),   # ribbon: before the fitted range
          (420, 620),    # text0
          (1200, 560)]   # text3


def path(pid, points, dx, dy):
    return {"id": pid, "name": "p%d" % pid, "origin": "0 0 0", "visible": True,
            "path": {"closed": False, "points": [{"position": "%g %g 0" % (x + dx, y + dy), "mode": 0} for x, y in points]}}


def make(out):
    for sub in ('materials', 'models', 'fonts'):
        os.makedirs(out + '/' + sub, exist_ok=True)
    shutil.copy(ASSETS + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf')
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericimage4", "textures": ["util/white"]}]}, open(out + '/materials/deform.json', 'w'))
    json.dump({"autosize": False, "material": "materials/deform.json"}, open(out + '/models/deform.json', 'w'))
    layers = []

    def layer(oid, name, source, settings, **members):
        entry = {"id": oid, "name": name, "origin": "0 0 0", "visible": True, "pathdeform": True, "pathdeformsource": source,
                 "alpha": {"script": SCRIPT % (name, name), "scriptproperties": {}, "value": 1.0}}
        entry.update(settings)
        entry.update(members)
        layers.append(entry)

    text = dict(text="Cursor on a path", font="fonts/mono.ttf", pointsize=14, color="1 1 1")
    layer(20, 'reveal', 10, dict(pathdeformmode=2, pathdeformprogress=0.5), image="models/deform.json", size="400 80", color="1 0.3 0.3")
    layer(21, 'ribbon', 11, dict(pathdeformprogress=0.5), image="models/deform.json", size="300 80", color="0.3 1 0.3")
    layer(22, 'text0', 12, dict(pathdeformmode=0, pathdeformprogress=0.5), **text)
    layer(23, 'text3', 13, dict(pathdeformmode=3, pathdeformprogress=0.5), **text)
    lines = [{"id": 30 + i, "name": "line_" + name, "text": name + " n=0", "font": "fonts/mono.ttf", "pointsize": 10,
              "origin": "500 %d 0" % (400 - 60 * i), "color": "1 1 1", "visible": True, "horizontalalign": "left"}
             for i, name in enumerate(('reveal', 'ribbon', 'text0', 'text3'))]
    paths = [path(10, CURVE, 700, 800), path(11, LINE, 1250, 900), path(12, LINE, 150, 620), path(13, LINE, 900, 560)]
    json.dump({"file": "scene.json", "type": "scene", "title": "path cursor", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    json.dump({"version": 4, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": paths + layers + lines}, open(out + '/scene.json', 'w'), indent=1)


def plan(kind):
    if kind == 'we':
        return ' '.join('%d,%d,c' % (4 + x * 1916 / 1920, 30 + (1080 - y) * 1050 / 1080) for x, y in CLICKS)
    return ';'.join('%.1f:%.5f,%.5f,d;%.1f:%.5f,%.5f' % (1 + n, x / 1920, y / 1080, 1.3 + n, x / 1920, y / 1080)
                    for n, (x, y) in enumerate(CLICKS))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 3 and sys.argv[1] == 'plan':
        print(plan(sys.argv[2]))
    else:
        sys.exit(__doc__)

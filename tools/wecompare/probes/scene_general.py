#!/usr/bin/env python3
"""Scene `general` settings over Knight's background in live WE and in this engine: bloom, HDR bloom, clear colour, ambient and
skylight colours.

    scene_general.py make <outdir> key=value [key=value ...]     e.g. bloom=true bloomstrength=3 bloomthreshold=0.5
"""
import json
import os
import subprocess
import sys

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'


def value(text):
    text = text.replace('_', ' ') if text[:1].isdigit() and '_' in text else text
    if text in ('true', 'false'):
        return text == 'true'
    try:
        return int(text) if text.lstrip('-').isdigit() else float(text)
    except ValueError:
        return text


def make(out, settings):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "scene general", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    general = {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.1 0.1 0.3", "bloom": False, "cameraparallax": False}
    general.update(settings)
    objects = [{"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": True,
                "brightness": 1.5}]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"}, "general": general, "objects": objects},
              open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], {a.split('=')[0]: value(a.split('=', 1)[1]) for a in sys.argv[3:]})
    else:
        sys.exit(__doc__)

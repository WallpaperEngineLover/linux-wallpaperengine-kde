#!/usr/bin/env python3
"""Which workshop items really use Wallpaper Engine 2.9 features, read from their files (descriptions rarely say).

    scan_29.py [ids...]        default: every scene item in LWE_WORKSHOP_DIR

Prints one line per item with the features found and the files they are in. "v26 model" alone only means the item was
made with the 2.9 editor.
"""
import collections
import json
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from unpack_pkg import entries  # noqa: E402

W = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960')
ENABLED = rb'\s*:\s*(?:1|true|\{)'
TEXT = {
    'soft particles': rb'"SOFTBLENDING"\s*:\s*[1-9]',
    'vertex colours': rb'"VERTEXCOLOR"\s*:\s*[1-9]',
    'blended shadow caster': rb'"castshadowalphatocoverage"' + ENABLED,
    'colorwrite off': rb'"colorwrite"\s*:\s*"disabled"',
    'global animation': rb'"globalanimation"\s*:|"globalanimations"\s*:\s*\[\s*\{',
    'state machine': rb'"statemachine"\s*:',
    'blend animation': rb'"blendanimation"\s*:',
    'puppet shadow depth': rb'"puppetshadowdepth"\s*:',
    'static model collision': rb'"collisionmodelstatic"',
    'distancetocamera remap': rb'"distancetocamera"',
    'movement / force path': rb'"(?:movementpath|forcepath|layerpath)"',
    'per axis clamp': rb'"clamp[uv]"' + ENABLED,
    'light penumbra': rb'"penumbra"\s*:',
    'appearances': rb'"appearance(?:s|groups|selections)"\s*:',
    'billboard4': rb'"billboard4"',
    'quick effect': rb'"quickeffect"',
}
TEXT = {name: re.compile(pattern) for name, pattern in TEXT.items()}


def files_of(folder):
    package = os.path.join(folder, 'scene.pkg')
    if os.path.exists(package):
        yield from entries(package, ('.json', '.mdl', '.tex', '.js'))
        return
    for root, _, names in os.walk(folder):
        for name in names:
            if name.lower().endswith(('.json', '.mdl', '.tex', '.js')):
                path = os.path.join(root, name)
                yield os.path.relpath(path, folder), open(path, 'rb').read()


def scene_features(data):
    try:
        objects = json.loads(data).get('objects', [])
    except (ValueError, AttributeError):
        return
    for entry in objects:
        if not isinstance(entry, dict):
            continue
        if isinstance(entry.get('sprite'), str):
            yield 'sprite layer'
        if entry.get('path') and not isinstance(entry.get('camera'), str):
            yield 'path object'
        if entry.get('image') and entry.get('castshadow') not in (None, False):
            yield 'image layer shadow'


def scan(folder):
    found = collections.defaultdict(list)
    for name, data in files_of(folder):
        lower = name.lower()
        if lower.endswith('.mdl'):
            if data.startswith(b'MDLV') and data[4:8].isdigit() and int(data[4:8]) >= 26:
                found['v26 model'].append(name)
        elif lower.endswith('.tex'):
            if data.startswith(b'TEXV') and len(data) > 26 and int.from_bytes(data[22:26], 'little') & 0x780:
                found['per axis clamp'].append(name)
        else:
            for feature, pattern in TEXT.items():
                if pattern.search(data):
                    found[feature].append(name)
            if lower.endswith('scene.json'):
                for feature in scene_features(data):
                    found[feature].append(name)
    return found


def main():
    ids = sys.argv[1:] or sorted(os.listdir(W))
    for item in ids:
        folder = os.path.join(W, item)
        if not os.path.isdir(folder):
            print(item, 'not installed')
            continue
        try:
            found = scan(folder)
        except (ValueError, OSError) as failure:
            print(item, 'unreadable:', failure)
            continue
        if found or sys.argv[1:]:
            print(item, '; '.join('%s (%d: %s)' % (k, len(v), v[0]) for k, v in sorted(found.items())) or 'nothing from 2.9')


if __name__ == '__main__':
    main()

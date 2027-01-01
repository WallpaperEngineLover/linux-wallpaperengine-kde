#!/usr/bin/env python3
"""The sheet a puppet is cut from, through the real resourcecompiler64.exe and through lwe-editor-tool:
a sheet cropped on import (`croptransparent` in its .tex-json) and texture channels, whose pictures count as part of the
sheet. Both files have to be byte identical, or both refused with the same message.

    appearance_sheet.py [work dir [variant...]]
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

import compile_appearances as ca

BASES = {'uv': lambda: ca.locked([ca.group()]), 'mesh': lambda: ca.locked([ca.group('mesh')]),
         'auto_uv': lambda: ca.automatic([ca.group()]), 'auto_mesh': lambda: ca.automatic([ca.group('mesh')]),
         'auto_plain': lambda: ca.without_groups(ca.automatic([ca.group()]))}
CROP = {'croptransparent': True, 'cropx0': 6, 'cropy0': 4, 'cropx1': 240, 'cropy1': 116, 'croppadding': 0}
VARIANTS = {
    'plain': {},
    'crop': {'crop': CROP},
    'crop_padded': {'crop': dict(CROP, croppadding=3)},
    'crop_off': {'crop': dict(CROP, croptransparent=False)},
    'channel': {'channel': (256, 128)},
    'channel_moved': {'channel': (256, 128), 'moved': True},
    'channel_half': {'channel': (128, 64)},
    'channel_noalpha': {'channel': (256, 128), 'moved': True, 'alphawriting': 'disabled'},
    'channel_crop': {'channel': (256, 128), 'crop': CROP},
    'channel_crop_small': {'channel': (128, 64), 'crop': CROP},
    'channel_lost': {'channel': None},
}


def picture(boxes, size=(256, 128)):
    pixels = np.zeros((ca.H, ca.W, 4), np.uint8)
    for x, y, w, h in boxes:
        pixels[y:y + h, x:x + w] = [200, 120, 60, 255]
    image = Image.fromarray(pixels, 'RGBA')
    return image if size == (ca.W, ca.H) else image.resize(size, Image.NEAREST)


def compile_we(kind, source, out, *more):
    done = subprocess.run([ca.COMPILE, kind, source, out, *more], capture_output=True, text=True,
                          env=dict(os.environ, WE_COMPILE_CWD_ROOT='1', WE_WINEDEBUG='+debugstr'))
    said = [line.split('OutputDebugStringA ', 1)[1].strip('"').replace('\\n', '')
            for line in (done.stdout + done.stderr).splitlines() if 'OutputDebugStringA ' in line]
    return said[-1] if said else ''


def project(work, variant):
    rules = VARIANTS[variant]
    root = os.path.join(work, variant)
    for sub in ('models', 'materials', 'out'):
        os.makedirs(os.path.join(root, sub), exist_ok=True)
    eyes = ca.EYES[:2] if 'channel' in rules and not rules.get('moved') else ca.EYES
    picture([ca.BODY] + eyes).save(root + '/materials/sheet.png')
    json.dump(dict({'format': 'rgba8888'}, **rules.get('crop', {})), open(root + '/materials/sheet.tex-json', 'w'))
    compile_we('tex', root + '/materials/sheet.png', root + '/materials/sheet.tex', root + '/materials/sheet.tex-json')
    if rules.get('channel'):
        extra = (90, 40, 30, 20) if rules.get('moved') else ca.EYES[2]
        picture([extra], rules['channel']).save(root + '/materials/extra.png')
    if 'channel' in rules:
        step = {'shader': 'puppettexturechannels', 'blending': 'normal', 'textures': ['sheet', 'extra'], 'combos': {'BLENDROWCOUNT': 1}}
        if rules.get('alphawriting'):
            step['alphawriting'] = rules['alphawriting']
        json.dump({'passes': [step]}, open(root + '/materials/sheet_channelmap.json', 'w'))
    return root


def run(root, variant, base):
    document = BASES[base]()
    if 'channel' in VARIANTS[variant]:
        document['texturechannels'] = {'material': 'materials/sheet_channelmap.json', 'channels': [
            {'id': 7, 'texture': 'materials/extra.png', 'elements': [{
                'flipped': False, 'posx0': 10, 'posy0': 20, 'posx1': 50, 'posy1': 60, 'uvx0': 0.0, 'uvy0': 0.0, 'uvx1': 1.0, 'uvy1': 1.0}]}]}
    source = '%s/models/%s.json' % (root, base)
    json.dump(document, open(source, 'w'), indent=1)
    real, mine = ('%s/out/%s%s' % (root, base, end) for end in ('.mdl', '.mine.mdl'))
    for path in (real, mine):
        if os.path.exists(path):
            os.unlink(path)
    said = compile_we('mdl', source, real)
    done = subprocess.run([ca.TOOL, 'mdl', source, mine, root + '/materials/sheet.png'], capture_output=True, text=True)
    ours = done.stderr.strip().splitlines()[-1].removeprefix('puppet compiler: ') if done.stderr.strip() else ''
    if not os.path.exists(real) or not os.path.exists(mine):
        same = os.path.exists(real) == os.path.exists(mine) and said == ours
        return same, 'WE %s, ours %s' % (said or 'compiles', ours or 'compiles')
    a, b = open(real, 'rb').read(), open(mine, 'rb').read()
    return a == b, 'identical' if a == b else 'DIFFERS (%d / %d bytes)' % (len(a), len(b))


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'appearance_sheet_work')
    good = total = 0
    for variant in sys.argv[2:] or VARIANTS:
        root = project(work, variant)
        for base in BASES:
            same, text = run(root, variant, base)
            good, total = good + same, total + 1
            print('%-20s %-10s %s' % (variant, base, text), flush=True)
    print('%d of %d match' % (good, total))


if __name__ == '__main__':
    main()

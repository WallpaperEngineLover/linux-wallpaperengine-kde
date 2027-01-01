#!/usr/bin/env python3
"""Puppet Sheet Creation: our editor's whole flow against a project the real 2.9 editor made.

    sheet_case.py <we project> <we temp/edit dir> <work dir>

<we project> is the project folder after OK in WE's Puppet Sheet Creation (materials/<name>_sheet.tex-json with the
editor.charactersheet metadata, models/<name>_puppet.json / .mdl); <we temp/edit dir> is WE's projects/temp/edit right
after it, which still holds the cut of each limb (limb_fb_<n>.png foreground, limb_bg_<n>.png rebuilt background,
limb_depth_fill_mask_<n>.png, src.png). Only one limb under the body is handled (the files are matched by number in
the order WE wrote them: background, foreground, mask, depth fill).

Runs `lwe-editor --sheet-case` (offscreen) on those cuts with WE's pivot, then prints which puppet bytes differ (the
material name inside the .mdl aside), the metadata keys that differ and whether the mesh vertices and weights match.
LWE_ONNXRUNTIME and --assets as for the editor (the depth EXRs need the models).
"""
import glob
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = HERE + '/../../..'
EDITOR = os.environ.get('LWE_EDITOR', ROOT + '/build/output/lwe-editor')
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def numbered(folder, prefix):
    found = sorted(glob.glob('%s/%s_*.png' % (folder, prefix)), key=lambda p: int(re.findall(r'(\d+)\.png$', p)[0]))
    return found[-1]


def walk(a, b, path=''):
    if isinstance(a, dict) and isinstance(b, dict):
        for k in sorted(set(a) | set(b)):
            if k not in a:
                print('  only ours', path + '/' + k)
            elif k not in b:
                print('  only WE  ', path + '/' + k)
            else:
                walk(a[k], b[k], path + '/' + k)
    elif isinstance(a, list) and isinstance(b, list) and len(a) == len(b):
        for i, (x, y) in enumerate(zip(a, b)):
            walk(x, y, '%s[%d]' % (path, i))
    elif isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool):
        if abs(a - b) > 1e-6:
            print('  differs  ', path, a, b)
    elif a != b:
        print('  differs  ', path, json.dumps(a)[:60], '|', json.dumps(b)[:60])


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    project, temp, work = sys.argv[1:]
    meta_file = glob.glob(project + '/materials/*_sheet.tex-json')[0]
    meta = json.load(open(meta_file))['editor']['charactersheet']
    limb = [l for l in meta['limbs'] if l['id'] != 'sheet_body'][0]

    os.makedirs(work, exist_ok=True)
    shutil.copy(temp + '/src.png', work + '/src.png')
    shutil.copy(numbered(temp, 'limb_fb'), work + '/fg.png')
    shutil.copy(numbered(temp, 'limb_bg'), work + '/bg.png')
    shutil.copy(numbered(temp, 'limb_depth_fill_mask'), work + '/fill.png')
    case = {'source': 'src.png', 'limbs': [{'name': limb['name'], 'parent': 0, 'foreground': 'fg.png',
                                             'background': 'bg.png', 'fill': 'fill.png'}]}
    if 'state' in limb:
        case['limbs'][0]['state'] = limb['state']
    if 'pivot' in limb:
        case['limbs'][0]['pivot'] = [limb['pivot']['source']['x'], limb['pivot']['source']['y']]
    json.dump(case, open(work + '/case.json', 'w'))
    shutil.rmtree(work + '/ours', ignore_errors=True)
    env = dict(os.environ, QT_QPA_PLATFORM='offscreen')
    env.pop('DISPLAY', None)
    env.pop('WAYLAND_DISPLAY', None)
    subprocess.run([EDITOR, '--assets', ASSETS, '--sheet-case', work], env=env, check=True)

    theirs = open(glob.glob(project + '/models/*_puppet.mdl')[0], 'rb').read()
    ours = open(glob.glob(work + '/ours/models/*_puppet.mdl')[0], 'rb').read()
    def without_name(data):
        start = data.index(b'materials/')
        return data[:start], data[data.index(b'\0', start):]
    pairs = list(zip(without_name(theirs), without_name(ours)))
    diff = sum(a != b for one, other in pairs for a, b in zip(one, other))
    print('puppet .mdl: %s / %s bytes around the material name, %d differ' % (
        [len(a) for a, _ in pairs], [len(b) for _, b in pairs], diff))

    our_meta = json.load(open(glob.glob(work + '/ours/materials/*_sheet.tex-json')[0]))
    print('texture json:')
    walk(json.load(open(meta_file)), our_meta)

    we_puppet = json.load(open(glob.glob(project + '/models/*_puppet.json')[0]))
    our_puppet = json.load(open(glob.glob(work + '/ours/models/*_puppet.json')[0]))
    we_weights, our_weights = we_puppet['puppet'].pop('weights'), our_puppet['puppet'].pop('weights')
    our_puppet.pop('lwe', None)
    print('puppet json:')
    walk(we_puppet, our_puppet)
    same = [a['localpos'].split()[:2] == b['localpos'].split()[:2] and a['weights'] == b['weights']
            for a, b in zip(we_weights, our_weights)]
    print('mesh: %d / %d vertices, %d with the same position and weights' % (
        len(we_weights), len(our_weights), same.count(True)))


if __name__ == '__main__':
    main()

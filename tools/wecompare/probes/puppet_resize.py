#!/usr/bin/env python3
"""Puppets whose picture got another size, WE's editor against ours: where vertices, bones, poses and clips go.

    puppet_resize.py make <share folder of the VM> <project>       one image layer with a puppet per case, each picture larger or
                                                                   smaller than the one its puppet was made with
    puppet_resize.py compare <project> <project WE saved>          the files WE wrote against `lwe-editor-tool puppet-resize`

The sources are puppets WE's editor saved in the Windows VM. WE moves them while it opens the project, Ctrl+S writes them.
"""
import copy
import json
import math
import os
import shutil
import subprocess
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.environ.get('LWE_EDITOR_TOOL', HERE + '/../../../build/output/lwe-editor-tool')
SHEET = 'out_sheet_2026_12_24', 'sheettest_puppet', 'sheettest_sheet'
MESH = 'out2/tbrproj', 'tbr_puppet', 'tbr'
PLAIN = 'plain_psd_2C24E9D9F0E649E299AEE20985A01E09'
PARTS = 'psd_plain', PLAIN + '_puppet', PLAIN


def turned(source):
    """a turned root, a second root without a pose, clip bones without origin and with an empty one"""
    puppet = source['puppet']
    root = puppet['bones'][0]
    root['angles'] = '0 0 0.4'
    c, s = math.cos(0.3), math.sin(0.3)
    puppet['referencepose'][0]['transform'] = '%g %g 0 0 %g %g 0 0 0 0 1 0 -10 25 0 1' % (c, s, -s, c)
    other = copy.deepcopy(root)
    other.update(id=77, name='second', origin='100 -50 0', angles='0 0 -0.6')
    puppet['bones'].append(other)
    clip = source['animations'][0]
    second = copy.deepcopy(clip)
    second.update(id=91, name='empty tracks')
    third = copy.deepcopy(clip)
    third.update(id=92, name='keys')
    del clip['bones'][0]['origin']
    second['bones'][0]['origin'] = {'c0': [], 'c1': [], 'c2': []}
    added = copy.deepcopy(third['bones'][0])
    added['id'] = 77
    third['bones'].append(added)
    empty = copy.deepcopy(second['bones'][0])
    empty['id'] = 77
    second['bones'].append(empty)
    source['animations'] += [second, third]


def current(source):
    source.update(version='PUED0003', skinning=True, animations=None, poses=None, texturechannels=None, materialbasedirectory='')
    source['editor']['textureorigin'] = '-256 256'


def locked(source):
    """a mesh of its own next to WE's appearances"""
    bone = source['puppet']['bones'][0]['id']
    corners = [(80, 60), (200, 60), (200, 200), (80, 200)]
    source['puppet']['vertices'] = [
        {'id': 900 + n, 'indices': '%d %d %d %d' % ((bone,) * 4), 'offset': '0 0 0', 'position': '%g %g 0' % (x - 182, 189.5 - y),
         'uvs': '%.6f %.6f' % (x / 364, y / 379), 'vertexisland': 950, 'weights': '1 0 0 0'} for n, (x, y) in enumerate(corners)]
    source['puppet']['faces'] = [[0, 1, 2], [0, 2, 3]]


CASES = {
    'grown': (SHEET, 126, 110, None),
    'turned': (SHEET, 126, 110, turned),
    'smaller': (SHEET, -14, -20, None),
    'mesh': (MESH, 128, 88, current),
    'parts': (PARTS, 116, 81, None),
    'partsmesh': (PARTS, 116, 81, locked),
    'trimmed': (PARTS, -10, -10, None),
    # the drawings no longer fit: WE warns and leaves the file as it is
    'cut': (PARTS, -20, -60, None),
}


def make(share, out):
    if os.path.isdir(out) and os.listdir(out) and not os.path.isfile(out + '/scene.json'):
        sys.exit(f'{out} is not an earlier result of this probe, pick another folder')
    shutil.rmtree(out, ignore_errors=True)
    for folder in ('models', 'materials'):
        os.makedirs(out + '/' + folder)
    scene = json.load(open(share + '/psd_plain/scene.json'))
    like = next(o for o in scene['objects'] if 'image' in o)
    scene['objects'] = []
    scene['general']['orthogonalprojection'] = {'width': 1920, 'height': 1080}
    json.dump({'file': 'scene.json', 'type': 'scene', 'title': os.path.basename(out), 'general': {'properties': {}}},
              open(out + '/project.json', 'w'))
    for n, (name, ((project, puppet, picture), wide, high, change)) in enumerate(CASES.items()):
        root = share + '/' + project
        source = json.load(open('%s/models/%s.json' % (root, puppet)))
        if change:
            change(source)
        source['puppet'].update(texture='materials/' + name, material='materials/%s.json' % name)
        json.dump(source, open('%s/models/%s_puppet.json' % (out, name), 'w'), indent=1)
        shutil.copy('%s/models/%s.mdl' % (root, puppet), '%s/models/%s_puppet.mdl' % (out, name))
        json.dump({'autosize': True, 'material': 'materials/%s.json' % name, 'puppet': 'models/%s_puppet.mdl' % name},
                  open('%s/models/%s.json' % (out, name), 'w'))
        material = json.load(open('%s/materials/%s.json' % (root, 'sheettest' if project == SHEET[0] else picture)))
        material['passes'][0]['textures'] = [name]
        json.dump(material, open('%s/materials/%s.json' % (out, name), 'w'))
        old = Image.open('%s/materials/%s.png' % (root, picture)).convert('RGBA')
        new = Image.new('RGBA', (old.width + wide, old.height + high))
        new.paste(old, (0, 0))
        new.save('%s/materials/%s.png' % (out, name))
        json.dump({'clampuvs': True, 'format': 'rgba8888'}, open('%s/materials/%s.tex-json' % (out, name), 'w'))
        subprocess.run([TOOL, 'tex'] + ['%s/materials/%s.%s' % (out, name, end) for end in ('png', 'tex', 'tex-json')], check=True)
        layer = {k: v for k, v in like.items() if k not in ('animationlayers', 'effects')}
        layer.update(id=300 + n, name=name, image='models/%s.json' % name, origin='%d 540 0' % (120 + 230 * n), scale='0.5 0.5 1',
                     size='%d %d' % new.size)
        scene['objects'].append(layer)
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)


def differences(ours, theirs, where=''):
    if isinstance(ours, dict) and isinstance(theirs, dict):
        return [d for k in sorted(set(ours) | set(theirs)) for d in differences(ours.get(k), theirs.get(k), where + '/' + k)]
    if isinstance(ours, list) and isinstance(theirs, list) and len(ours) == len(theirs):
        return [d for i, (a, b) in enumerate(zip(ours, theirs)) for d in differences(a, b, '%s/%d' % (where, i))]
    try:
        a, b = [[float(v) for v in str(side).split()] for side in (ours, theirs)]
        if a and len(a) == len(b) and all(abs(x - y) <= 2e-4 for x, y in zip(a, b)):
            return []
    except ValueError:
        pass
    return [] if ours == theirs else ['%s: ours %s, WE %s' % (where, str(ours)[:90], str(theirs)[:90])]


def compare(project, saved):
    bad = 0
    for name in CASES:
        path = 'models/%s_puppet.json' % name
        refused = name == 'cut'
        size = Image.open('%s/materials/%s.png' % (project, name)).size
        before = json.load(open(project + '/' + path))
        run = subprocess.run([TOOL, 'puppet-resize', project + '/' + path, *map(str, size)], capture_output=True, text=True)
        ours = before if refused else json.loads(run.stdout)
        theirs = json.load(open(saved + '/' + path))
        wrong = differences(ours, theirs)
        if refused != (run.returncode == 1) or run.returncode not in (0, 1):
            wrong.append('refused' if run.returncode else 'not refused')
        if not refused and not differences(before, theirs):
            wrong.append('WE changed nothing here')
        bad += bool(wrong)
        print(name, '%dx%d' % size, '-', 'same' if not wrong else '%d differ\n  ' % len(wrong) + '\n  '.join(wrong[:12]))
    return bad


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == 'compare':
        sys.exit(1 if compare(sys.argv[2], sys.argv[3]) else 0)
    else:
        sys.exit(__doc__)

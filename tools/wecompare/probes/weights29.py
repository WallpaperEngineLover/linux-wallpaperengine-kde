#!/usr/bin/env python3
"""The editor's automatic bone weights: ours (AutoWeights, a port of wallpaperui 2.8.42) against wallpaperui 2.9.74's
own generator (sub_1804F1F30), called under Wine by tools/wecompare/wine/sheet_driver.c ("gen").

    weights29.py <case dir>...     (a dir holds <name>.png and <name>_puppet.json)
    weights29.py --sheet N [seed]  N random puppet sheets (limbs overlapping their parent, pivots at the overlap): the
                                   weights of our sheet puppet against WE's generator given the same hints and joint
                                   blends; then the joint blends themselves: ours (sheetJoint) against WE's builder
                                   (sub_1801A5660) on the same sheet; most sheets get one or two bones added by hand
                                   whose old weights are carried over (sub_1804F1080; WEIGHTS29_CARRY=0 leaves
                                   them out)

Both get the same mesh and bones (lwe-editor-tool weightcase); vertex islands are the mesh's connected pieces. Prints the
vertices whose four weights differ by more than 1e-5 per case.
"""
import json
import os
import subprocess
import sys
import tempfile

from we_dll import build_driver, run_driver

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = HERE + '/../../..'
TOOL = os.environ.get('LWE_EDITOR_TOOL', ROOT + '/build/output/lwe-editor-tool')


def islands(count, faces):
    parent = list(range(count))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for f in faces:
        for k in (1, 2):
            parent[find(f[k])] = find(f[0])
    ids = {}
    return [ids.setdefault(find(i), len(ids) + 1) for i in range(count)]


def mesh_lines(case):
    lines = ['bone %d %r %r' % (b[2], b[0], b[1]) for b in case['bones']]
    isl = islands(len(case['points']), case['faces'])
    lines += ['vertex %r %r %d' % (p[0], p[1], i) for p, i in zip(case['points'], isl)]
    return lines + ['tri %d %d %d' % tuple(f) for f in case['faces']]


def generated(work, exe, request):
    """the weights WE gives the vertices of every request, and all it printed"""
    with open(work + '/request.txt', 'w') as f:
        f.write('\n'.join(request) + '\n')
    out = run_driver(exe, work + '/request.txt', timeout=3600, text=True).stdout
    blocks = []
    for line in out.splitlines():
        if line.startswith('gw '):
            parts = line.split()
            if parts[1] == '0':
                blocks.append([])
            blocks[-1].append([float(x) for x in parts[2:]])
    return blocks, out


def weights_of(slots):
    w = {}
    for b, x in zip(slots[:4], slots[4:]):
        if x > 1e-7:
            w[int(b)] = w.get(int(b), 0.0) + float(x)
    return w


CARRY = os.environ.get('WEIGHTS29_CARRY', '1') == '1'


def sheet_cases(work, count, seed):
    import random
    from PIL import Image, ImageDraw
    rng = random.Random(seed)
    made = []
    for n in range(count):
        w, h = rng.randint(160, 320), rng.randint(160, 320)
        base = Image.new('RGBA', (w, h), (0, 0, 0, 0))
        ImageDraw.Draw(base).ellipse([w * 0.2, h * 0.15, w * 0.8, h * 0.85], fill=(200, 120, 90, 255))
        images, limbs = [], [{'id': 'sheet_body', 'name': 'Body'}]
        body = base.copy()
        path = '%s/s%d_body.png' % (work, n)
        body.save(path)
        images.append({'id': 'sheet_body', 'image': path})
        for k in range(rng.randint(1, 3)):
            limb = Image.new('RGBA', (w, h), (0, 0, 0, 0))
            x0, y0 = rng.randint(int(w * 0.1), int(w * 0.6)), rng.randint(int(h * 0.1), int(h * 0.6))
            x1, y1 = min(w - 2, x0 + rng.randint(30, w // 2)), min(h - 2, y0 + rng.randint(20, h // 3))
            ImageDraw.Draw(limb).rectangle([x0, y0, x1, y1], fill=(60, 90 + 40 * k, 200, 255))
            path = '%s/s%d_limb%d.png' % (work, n, k)
            limb.save(path)
            px = x0 + (x1 - x0) * 0.2 if rng.random() < 0.7 else max(1, x0 - rng.randint(3, 20))
            pivot = [round(px / w, 4), round((y0 + y1) / 2 / h, 4)]
            lid = 'limb_%d' % (k + 1)
            images.append({'id': lid, 'image': path, 'pivot': pivot})
            limbs.append({'id': lid, 'parent': 'sheet_body', 'name': lid, 'pivot': pivot,
                          'background': rng.random() < 0.25, 'smooth': rng.random() < 0.85})
        req = {'width': w, 'height': h, 'images': images, 'limbs': limbs}
        if CARRY and rng.random() < 0.8:
            extra = []
            for e in range(rng.randint(1, 2)):
                cx, cy = rng.uniform(-w * 0.4, w * 0.4), rng.uniform(-h * 0.4, h * 0.4)
                points = []
                for q in range(rng.randint(20, 120)):
                    px, py = rng.uniform(-w * 0.5, w * 0.5), rng.uniform(-h * 0.5, h * 0.5)
                    d = ((px - cx) ** 2 + (py - cy) ** 2) ** 0.5
                    points.append([round(px, 3), round(py, 3), round(max(0.0, 1.0 - d / (w * 0.3)) * rng.choice([1, 1, 0.6]), 5)])
                extra.append({'x': round(cx, 3), 'y': round(cy, 3), 'parent': rng.randint(0, len(limbs) - 1),
                              'points': points})
            req['extra'] = extra
        with open('%s/s%d.json' % (work, n), 'w') as f:
            json.dump(req, f)
        made.append(('s%d' % n, '%s/s%d.json' % (work, n)))
    return made


def main():
    work = tempfile.mkdtemp(prefix='weights29_')
    if len(sys.argv) > 2 and sys.argv[1] == '--sheet':
        return run_sheets(work, int(sys.argv[2]), int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    exe = work + '/sheet_driver.exe'
    build_driver(exe)
    request = []
    cases = []
    for folder in sys.argv[1:]:
        name = os.path.basename(folder.rstrip('/'))
        puppet = os.path.join(folder, name + '_puppet.json')
        picture = os.path.join(folder, name + '.png')
        if not os.path.exists(puppet) or not os.path.exists(picture):
            continue
        out = '%s/%s.json' % (work, name)
        r = subprocess.run([TOOL, 'weightcase', puppet, picture, out], capture_output=True, text=True)
        if r.returncode != 0:
            print(name, 'skipped:', r.stderr.strip()[:120])
            continue
        case = json.load(open(out))
        lines = mesh_lines(case)
        with open('%s/%s.gen' % (work, name), 'w') as f:
            f.write('\n'.join(lines) + '\n')
        request.append('gen %s/%s.gen' % (work, name))
        cases.append((name, case))
    blocks, out = generated(work, exe, request)
    for (name, case), theirs in zip(cases, blocks):
        bad = abs(len(case['weights']) - len(theirs))
        worst = 0.0
        for ours, we in zip(case['weights'], theirs):
            a, b = weights_of(ours), weights_of(we)
            d = max([abs(a.get(k, 0.0) - b.get(k, 0.0)) for k in set(a) | set(b)] + [0.0])
            worst = max(worst, d)
            bad += d > 1e-5
        print('%-12s %5d vertices, %4d differ (max %.4g)' % (name, len(case['weights']), bad, worst))
    if len(blocks) < len(cases):
        print('driver gave %d of %d cases:' % (len(blocks), len(cases)), out[-400:])
    print(work)


def run_sheets(work, count, seed):
    exe = work + '/sheet_driver.exe'
    build_driver(exe)
    request, cases = [], []
    for name, path in sheet_cases(work, count, seed):
        out = '%s/%s_case.json' % (work, name)
        r = subprocess.run([TOOL, 'sheetweights', path, out], capture_output=True, text=True)
        if r.returncode != 0:
            print(name, 'skipped:', r.stderr.strip()[:160])
            continue
        case = json.load(open(out))
        lines = mesh_lines(case)
        lines += ['hint %d %r %r' % (hnt[0], hnt[1], hnt[2]) for hnt in case['hints']]
        for c in case.get('carried', []):
            lines.append('carry %d %d' % (c['bone'], c['owner']))
            lines += ['pt %r %r %r' % tuple(p) for p in c['points']]
        for j in case['joints']:
            lines.append('joint %d %d %r %r %d' % (j['parent'], j['child'], j['x'], j['y'], 1 if j['outside'] else 0))
            lines += ['seg ' + ' '.join(repr(x) for x in g) for g in j['segments']]
        with open('%s/%s.gen' % (work, name), 'w') as f:
            f.write('\n'.join(lines) + '\n')
        request.append('gen %s/%s.gen' % (work, name))
        cases.append((name, case))
    blocks, out = generated(work, exe, request)
    for (name, case), theirs in zip(cases, blocks):
        bad, worst = abs(len(case['weights']) - len(theirs)), 0.0
        for ours, we in zip(case['weights'], theirs):
            a, b = weights_of(ours), weights_of(we)
            d = max([abs(a.get(k, 0.0) - b.get(k, 0.0)) for k in set(a) | set(b)] + [0.0])
            worst = max(worst, d)
            bad += d > 1e-4
        print('%-6s %5d vertices, %4d differ (max %.4g), %d joints' % (name, len(theirs), bad, worst,
                                                                     len(case['joints'])))
    if len(blocks) < len(cases):
        print('driver gave %d of %d cases:' % (len(blocks), len(cases)), out[-400:])
    compare_joints(work, exe, cases)
    print(work)


def compare_joints(work, exe, cases):
    request, calls = [], []
    for name, case in cases:
        lines = ['alpha %s_case.json.alpha %d %d' % (work + '/' + name, case['sheet'][0], case['sheet'][1])]
        for c in case['calls']:
            lines.append('call ' + ' '.join(str(v) for v in c['child'] + c['parent']) + ' %r %r %d %d %r %r 0 %d' % (
                c['pivot'][0], c['pivot'][1], case['source'][0], case['source'][1], c['origin'][0], c['origin'][1],
                1 if c['background'] else 0))
            calls.append((name, c))
        with open('%s/%s.joints' % (work, name), 'w') as f:
            f.write('\n'.join(lines) + '\n')
        request.append('joints %s/%s.joints' % (work, name))
    with open(work + '/joints.txt', 'w') as f:
        f.write('\n'.join(request) + '\n')
    out = run_driver(exe, work + '/joints.txt', text=True, timeout=3600).stdout
    theirs = []
    for line in out.splitlines():
        parts = line.split()
        if parts and parts[0] == 'js':
            theirs.append({'ok': parts[2] == '1', 'x': float(parts[5]), 'y': float(parts[6]), 'flag': int(parts[7]),
                           'segments': []})
        elif parts and parts[0] == 'jsg':
            theirs[-1]['segments'].append([float(v) for v in parts[1:]])
    same = 0
    for (name, ours), we in zip(calls, theirs):
        made = bool(we['segments'])
        problems = []
        if made != ours['made']:
            problems.append('made %s/%s' % (ours['made'], made))
        elif made:
            if abs(we['x'] - ours['x']) > 1e-3 or abs(we['y'] - ours['y']) > 1e-3:
                problems.append('joint (%g %g)/(%g %g)' % (ours['x'], ours['y'], we['x'], we['y']))
            if bool(we['flag']) != ours['outside']:
                problems.append('outside %s/%s' % (ours['outside'], bool(we['flag'])))
            if len(we['segments']) != len(ours['segments']):
                problems.append('segments %d/%d' % (len(ours['segments']), len(we['segments'])))
            else:
                worst = max([abs(a - b) for sa, sb in zip(ours['segments'], we['segments']) for a, b in zip(sa, sb)]
                            + [0.0])
                if worst > 1e-4:
                    problems.append('segment values off by %.4g' % worst)
        if problems:
            print('joint %s: %s' % (name, ', '.join(problems)))
        else:
            same += 1
    print('joints: %d of %d calls equal (driver gave %d)' % (same, len(calls), len(theirs)))


if __name__ == '__main__':
    main()

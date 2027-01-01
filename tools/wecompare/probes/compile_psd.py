#!/usr/bin/env python3
"""A puppet imported from a PSD (Editor/PsdPuppet) compiled by us and by the real resourcecompiler64 under Wine.

    compile_psd.py <work dir> [<file.psd>...]

Without files the characters of tools/make_psd_puppet.py (needs psd-tools, PYTHON names the interpreter that has it).
"""
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.abspath(__file__)) + '/../../..'
TOOL = os.environ.get('LWE_EDITOR_TOOL', ROOT + '/build/output/lwe-editor-tool')
COMPILE = ROOT + '/tools/wecompare/wine/we_compile.sh'


def size(png):
    head = open(png, 'rb').read(24)
    return int.from_bytes(head[16:20], 'big'), int.from_bytes(head[20:24], 'big')


def compare(work, psd):
    out = os.path.join(work, os.path.basename(psd)[:-4])
    subprocess.run([TOOL, 'psd', psd, out], check=True, stdout=subprocess.DEVNULL)
    png, source, real, mine = (out + '/' + name for name in ('materials/sheet.png', 'models/puppet.json', 'we.mdl', 'ours.mdl'))
    width, height = size(png)
    document = json.load(open(source))
    document['editor'] = {'width': width, 'height': height}
    document['puppet']['texture'] = 'materials/sheet'
    # the real one takes no bone with the id 0
    for bone in document['puppet']['bones']:
        bone['id'] += 1
    for pose in document['puppet']['referencepose']:
        pose['id'] += 1
    for sample in document['puppet']['weights']:
        sample['indices'] = ' '.join(str(int(index) + 1) for index in sample['indices'].split())
    json.dump(document, open(source, 'w'), indent=1)
    options = out + '/materials/sheet.tex-json'
    json.dump({'format': 'rgba8888', 'clampuvs': True}, open(options, 'w'))
    subprocess.run([COMPILE, 'tex', png, out + '/materials/sheet.tex', options], check=True, capture_output=True)
    if os.path.exists(real):
        os.remove(real)
    done = subprocess.run([COMPILE, 'mdl', source, real], capture_output=True, text=True, env=dict(os.environ, WE_COMPILE_CWD_ROOT='1'))
    ours = subprocess.run([TOOL, 'mdl', source, mine, png], capture_output=True, text=True)
    if not os.path.exists(real) or ours.returncode:
        print(os.path.basename(psd), 'WE:', done.stdout.strip()[-80:] or done.stderr.strip()[-80:], '| ours:', ours.stderr.strip() or 'ok')
        return False
    a, b = open(real, 'rb').read(), open(mine, 'rb').read()
    print(os.path.basename(psd), 'identical' if a == b else f'differs, {len(a)} / {len(b)} bytes, first at {next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))}')
    return a == b


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    work = os.path.abspath(sys.argv[1])
    os.makedirs(work, exist_ok=True)
    files = sys.argv[2:]
    for case in () if files else ('plain', 'changed'):
        files.append(f'{work}/{case}.psd')
        subprocess.run([os.environ.get('PYTHON', sys.executable), '-W', 'ignore', ROOT + '/tools/make_psd_puppet.py', files[-1], case], check=True)
    sys.exit(not all([compare(work, psd) for psd in files]))


if __name__ == '__main__':
    main()

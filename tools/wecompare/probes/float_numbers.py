#!/usr/bin/env python3
"""float_numbers.py <probe work dir with models/ and materials/> [work dir] [every nth]: puppet sources with every whole number written as a
float (5 -> 5.0) through resourcecompiler64 and `lwe-editor-tool mdl`: either both refuse the source or the files are byte identical.
"""
import glob
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.environ.get('LWE_EDITOR_TOOL', os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool'))


def floats(value):
    if isinstance(value, dict):
        return {k: floats(v) for k, v in value.items()}
    if isinstance(value, list):
        return [floats(v) for v in value]
    return float(value) if type(value) is int else value


def main():
    base = os.path.abspath(sys.argv[1])
    work = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else 'float_numbers_work')
    os.makedirs(work + '/models', exist_ok=True)
    if not os.path.lexists(work + '/materials'):
        os.symlink(base + '/materials', work + '/materials')
    sources = [p for p in sorted(glob.glob(base + '/models/*.json')) if 'puppet' in json.load(open(p))]

    def run(path):
        source = json.load(open(path))
        name = os.path.basename(path)[:-5]
        made, real, ours = (os.path.join(work, 'models' if e == '.json' else '', name + e) for e in ('.json', '.we.mdl', '.ours.mdl'))
        json.dump(floats(source), open(made, 'w'))
        for old in (real, ours):
            if os.path.exists(old):
                os.remove(old)
        sheet = os.path.join(base, str(source['puppet'].get('texture', 'materials/sheet')) + '.png')
        if not os.path.exists(sheet):
            sheet = os.path.join(base, os.path.basename(sheet))
        subprocess.run([COMPILE, 'mdl', made, real], capture_output=True, env=dict(os.environ, WE_COMPILE_CWD_ROOT='1'))
        our = subprocess.run([TOOL, 'mdl', made, ours, *([sheet] if sheet else [])], capture_output=True, text=True)
        has = os.path.exists(real), os.path.exists(ours)
        if has == (True, True):
            same = open(real, 'rb').read() == open(ours, 'rb').read()
            return name, same, 'identical' if same else 'DIFFERENT'
        if has == (False, False) and our.returncode != 1:
            return name, False, 'ours ended with %d on what WE refuses' % our.returncode
        return name, has[0] == has[1], ('both refuse', 'only ours compiles it')[has[1]] if not has[0] else 'only WE: ' + our.stderr.strip()

    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        results = list(pool.map(run, sources[::int(sys.argv[3]) if len(sys.argv) > 3 else 1]))
    for name, good, text in results:
        if not good or 'refuse' in text:
            print('%-24s %s%s' % (name, '' if good else '!! ', text))
    print('%d of %d agree' % (sum(good for _, good, _ in results), len(results)))


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main()

#!/usr/bin/env python3
"""odd_values.py <osmodel|puppet|options> [work dir] [base ...]: every key of a compiler input once with each of a dozen odd values (missing,
null, a text, -1, 0, 1, a fraction, true, a list, an object) through the real resourcecompiler64.exe and lwe-editor-tool.

Lists the cases that are not alike: DIFFERS (both wrote a file), OURS REFUSES (only the original wrote one) and CRASH; what only ours takes is
summed up. `osmodel` starts from osmodel.py's cases, `puppet` from the sources of compile_appearances.py and compile_expressions.py, `options` from
the "editor" object of a model's json. 1000 cases take about a minute.
"""
import copy
import io
import json
import os
import shutil
import subprocess
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_appearances  # noqa: E402
import compile_expressions as expressions  # noqa: E402
import compile_skel  # noqa: E402
import osmodel  # noqa: E402

COMPILE, TOOL = compile_skel.COMPILE, compile_skel.TOOL
GONE = object()
VALUES = [GONE, None, 'x', -1, 0, 1, 1.5, 1e10, True, False, [], {}]


def paths(value, path=()):
    if isinstance(value, dict):
        entries = list(value.items())
    else:
        entries = list(enumerate(value[:2])) if isinstance(value, list) else []
    for key, entry in entries:
        yield path + (key,)
        yield from paths(entry, path + (key,))


def changed(document, path, value):
    document = copy.deepcopy(document)
    at = document
    for key in path[:-1]:
        at = at[key]
    if value is GONE:
        del at[path[-1]]
    else:
        at[path[-1]] = value
    return document


def compare(real, mine, ours):
    if ours.returncode not in (0, 1):
        return 'CRASH %d' % ours.returncode
    a, b = (open(path, 'rb').read() if os.path.exists(path) else None for path in (real, mine))
    if a == b:
        return 'same' if a else 'both refuse'
    if a is None or b is None:
        return 'only ours' if a is None else 'OURS REFUSES'
    return 'DIFFERS'


class Osmodel:
    BASES = ['set_cycle', 'reparent', 'events', 'billboard']

    def __init__(self, work):
        self.folders = {}

    def base(self, name):
        keep, remove = {}, shutil.rmtree
        target = os.path.join(self.fresh('base_' + name), name + '.mdl')
        osmodel.shutil.rmtree = lambda folder: keep.update(folder=folder)
        try:
            osmodel.compile_case(name, target)
        finally:
            osmodel.shutil.rmtree = remove
        self.folders[name] = keep['folder']
        return json.load(open(os.path.join(keep['folder'], 'models', name + '.osmodel')))

    def fresh(self, name):
        folder = os.path.join(WORK, name)
        shutil.rmtree(folder, ignore_errors=True)
        os.makedirs(os.path.join(folder, 'models'))
        os.makedirs(os.path.join(folder, 'materials'))
        return folder

    def run(self, base, name, document):
        folder = self.fresh(name)
        model = os.path.join(folder, 'models', base)
        for end in ('.bin', '.json'):
            shutil.copy(os.path.join(self.folders[base], 'models', base + end), model + end)
        json.dump(document, open(model + '.osmodel', 'w'))
        real, mine = folder + '/real.mdl', folder + '/mine.mdl'
        subprocess.run([COMPILE, 'mdl', model + '.osmodel', real], capture_output=True)
        ours = subprocess.run([TOOL, 'osmdl', model + '.osmodel', mine, 'materials/models', model + '.json'], capture_output=True, text=True)
        result = compare(real, mine, ours), ours.stderr.strip()[:100]
        if result[0] in ('same', 'both refuse', 'only ours'):
            shutil.rmtree(folder)
        return result


class Puppet:
    BASES = ['moving', 'posed', 'switched', 'masked']

    def __init__(self, work):
        self.png = compile_appearances.prepare(work)

    def base(self, name):
        if name == 'posed':
            return compile_appearances.posed('uv', True)
        if name == 'switched':
            return compile_appearances.CASES['uv_clip']()
        if name == 'masked':
            return compile_appearances.CASES['mesh_masked']()
        key = expressions.key
        document = expressions.puppet([expressions.expression(expressions.TWO)], [expressions.clip({7: expressions.RAMP})])
        document['animations'][0].update(events=[{'name': 'step', 'frame': 2}], smoothing=0.5, stiffness=0.7, bones=[{
            'id': 1, 'origin': {'c0': [key(0, 0), key(4, 5)], 'c1': [key(0, 0, True), key(4, 3, True)]}, 'angles': {'c2': [key(0, 0), key(4, 0.5)]},
            'scale': {'c0': [key(0, 1), key(4, 2)]}, 'alpha': [key(0, 1), key(4, 0.5)], 'priorityoffset': [key(0, 0), key(4, 1)]}])
        document['puppet']['bones'][1].update(constraints={'simulation': True, 's': 7, 'd': 1, 'mr': 0.5},
                                              blendrules=[{'target': '0', 'type': 'rotation', 'weight': 0.5}])
        return document

    def run(self, base, name, document):
        source = os.path.join(WORK, 'models', name + '.json')
        real, mine = (os.path.join(WORK, 'out', name + end) for end in ('.mdl', '.mine.mdl'))
        json.dump(document, open(source, 'w'))
        for path in (real, mine):
            if os.path.exists(path):
                os.unlink(path)
        subprocess.run([COMPILE, 'mdl', source, real], capture_output=True, env=dict(os.environ, WE_COMPILE_CWD_ROOT='1'))
        ours = subprocess.run([TOOL, 'mdl', source, mine, self.png], capture_output=True, text=True)
        return compare(real, mine, ours), ours.stderr.strip()[:100]


class Options:
    BASES = ['editor']

    def __init__(self, work):
        pass

    def base(self, name):
        def place(x, y, z):
            return '1 0 0 0 0 1 0 0 0 0 1 0 %d %d %d 1' % (x, y, z)

        return {'vertexcolors': True, 'separatedtrs': False, 'editor': {
            'animationmapping': {'wave': 7},
            'attachments': [{'name': 'hand', 'bone': 'b1', 'transform': place(5, 6, 7)}, {'name': 'foot', 'bone': 'b0', 'transform': place(1, 2, 3)}],
            'events': [{'name': 'step', 'frame': 3, 'clip': 7, 'type': 1}, {'name': 'end', 'frame': 1, 'animation': 'wave', 'type': 0}],
            'constraints': [{'bone': 'b1', 'config': {'simulation': True, 's': 7, 'd': 1.5, 'a': '0 1 0', 'mr': 0.5}}],
            'clips': [{'id': 5, 'name': 'cut', 'animation': 'wave', 'start': 2, 'end': 9, 'frameoffset': 3, 'matchloop': True, 'rootmotion': 'b0',
                       'motionflags': 2048}]}}

    def run(self, base, name, document):
        scene = compile_skel.strip_scene(compile_skel.chain(2), {'wave': {'b1': {'R': compile_skel.spin(2, 40)}}})
        scene['json'] = ', ' + json.dumps(document)[1:-1]
        text = io.StringIO()
        same = compile_skel.run(WORK, name, scene, out=text)
        said = text.getvalue().split('\n')[0]
        if same:
            return 'same', ''
        if 'wrote nothing' in said:
            code = int(said.rsplit(' ', 1)[1])
            return ('only ours' if code in (0, 1) else 'CRASH %d' % code), said
        return ('OURS REFUSES' if 'failed' in said else 'DIFFERS'), said


def main():
    global WORK
    kinds = {'osmodel': Osmodel, 'puppet': Puppet, 'options': Options}
    if len(sys.argv) < 2 or sys.argv[1] not in kinds:
        sys.exit(__doc__)
    WORK = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else '/tmp/we_odd_' + sys.argv[1])
    os.makedirs(WORK, exist_ok=True)
    kind = kinds[sys.argv[1]](WORK)
    seen, jobs = set(), []
    for base in sys.argv[3:] or kind.BASES:
        document = kind.base(base)
        print(base, *kind.run(base, 'unchanged_' + base, document), flush=True)
        for path in paths(document):
            key = tuple('#' if isinstance(part, int) or part.isdigit() else part for part in path)
            if key not in seen:
                seen.add(key)
                jobs += [(base, 'c%d' % (len(jobs) + n), document, path, value) for n, value in enumerate(VALUES)]

    def one(job):
        base, name, document, path, value = job
        result, said = kind.run(base, name, changed(document, path, value))
        return result, base, '.'.join(map(str, path)), 'missing' if value is GONE else json.dumps(value), said

    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        results = list(pool.map(one, jobs))
    for result in results:
        if result[0] not in ('same', 'both refuse', 'only ours'):
            print(*result)
    print(', '.join('%s: %d' % entry for entry in Counter(result[0] for result in results).most_common()))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# Opens mutated copies of library scenes in lwe-editor (offscreen, never on a real display): a damaged scene.json, particle, model
# or puppet source must give an error or an editor with fewer panels, never a crash, a hang or a sanitizer report.
# usage: tools/check_editor_corrupt.py <lwe-editor> [--library <Workshop content folder>] [--rounds N] [--seed S] [--engine <engine>]
# Run it with the ASan + UBSan build for the memory errors that do not crash (ASAN_OPTIONS=detect_leaks=0).
import argparse, json, os, random, resource, shutil, subprocess, sys, tempfile

parser = argparse.ArgumentParser ()
parser.add_argument ('editor')
parser.add_argument ('--library', default=os.environ.get ('LWE_WORKSHOP_DIR'))
parser.add_argument ('--rounds', type=int, default=60)
parser.add_argument ('--seed', type=int, default=1)
parser.add_argument ('--engine')
parser.add_argument ('--extensions', default='.json,.tex-json,.tex,.mdl,.png,.jpg,.frag,.vert', help='the kinds of file that get damaged')
args = parser.parse_args ()

if not args.library:
    sys.exit ('give the Workshop content folder or set LWE_WORKSHOP_DIR')

env = {k: v for k, v in os.environ.items () if k not in ('DISPLAY', 'WAYLAND_DISPLAY')}
env['QT_QPA_PLATFORM'] = 'offscreen'
env['LWE_WORKSHOP_DIR'] = args.library
rng = random.Random (args.seed)
resource.setrlimit (resource.RLIMIT_CORE, (0, 0))


def run (*extra, timeout=180):
    command = [args.editor] + (['--engine', args.engine] if args.engine else []) + list (extra)
    return subprocess.run (command, env=env, capture_output=True, text=True, timeout=timeout)


def scenes ():
    out = run ('--list-library').stdout
    return [line.split ()[0] for line in out.splitlines () if len (line.split ()) > 2 and line.split ()[1] == 'scene' and line.split ()[2] == 'editable']


def mutate_json (value):
    paths = []

    def walk (node, path):
        paths.append (path)
        if isinstance (node, dict):
            for k, v in node.items ():
                walk (v, path + [k])
        elif isinstance (node, list):
            for i, v in enumerate (node):
                walk (v, path + [i])

    walk (value, [])
    path = rng.choice (paths)
    if not path:
        return value
    parent = value
    for step in path[:-1]:
        parent = parent[step]
    key = path[-1]
    kind = rng.choice (['drop', 'null', 'string', 'number', 'huge', 'negative', 'list', 'object', 'bool', 'nan'])
    if kind == 'drop':
        del parent[key]
    else:
        parent[key] = {'null': None, 'string': 'x' * rng.choice ([0, 1, 5, 3000]), 'number': rng.choice ([0, 1, 2, 7, 255]),
                       'huge': rng.choice ([1e30, 2 ** 40, 2 ** 63]), 'negative': rng.choice ([-1, -5, -2 ** 31]),
                       'list': [], 'object': {}, 'bool': rng.choice ([True, False]), 'nan': 'nan'}[kind]
    return value


def mutate_file (path):
    data = open (path, 'rb').read ()
    if path.endswith ('.json') and rng.random () < 0.8:
        try:
            text = json.loads (data.decode ('utf-8', 'replace'))
            open (path, 'w').write (json.dumps (mutate_json (text), indent=1))
            return 'json'
        except Exception:
            pass
    if not data:
        return 'empty'
    data = bytearray (data)
    kind = rng.choice (['flip', 'truncate', 'cut', 'dup'])
    if kind == 'flip':
        for _ in range (rng.choice ([1, 3, 20])):
            data[rng.randrange (len (data))] ^= 1 << rng.randrange (8)
    elif kind == 'truncate':
        data = data[:rng.randrange (len (data))]
    elif kind == 'cut':
        a = rng.randrange (len (data)); b = min (len (data), a + rng.choice ([1, 10, 200]))
        del data[a:b]
    else:
        a = rng.randrange (len (data)); data[a:a] = data[a:a + rng.choice ([1, 50, 500])]
    open (path, 'wb').write (bytes (data))
    return kind


def failed (result):
    text = result.stdout + result.stderr
    return result.returncode < 0 or result.returncode in (134, 139) or 'AddressSanitizer' in text or 'runtime error' in text


ids = scenes ()

if not ids:
    sys.exit (f'the editor lists no editable scene in {args.library}')

bad = 0
mutated = 0
refused = 0
opened = 0
work = tempfile.mkdtemp ()

try:
    for round_ in range (args.rounds):
        sid = rng.choice (ids)
        ws = os.path.join (work, 'ws')
        shutil.rmtree (ws, ignore_errors=True)
        try:
            first = run (os.path.join (args.library, sid), '--workspace', ws, '--select-all')
        except subprocess.TimeoutExpired:
            bad += 1
            print (f'FAIL round {round_} scene {sid} as it is, timeout')
            continue
        if failed (first):
            bad += 1
            print (f'FAIL round {round_} scene {sid} as it is, exit {first.returncode}')
            print ((first.stdout + first.stderr).strip ().splitlines ()[-3:])
            continue
        if 'panels built' not in first.stdout + first.stderr:
            continue
        project = os.path.join (ws, sid)
        if not os.path.isdir (project):
            continue
        candidates = []
        for root, _, names in os.walk (project):
            for name in names:
                if name.endswith (tuple (args.extensions.split (','))) and os.path.getsize (os.path.join (root, name)) > 0:
                    candidates.append (os.path.join (root, name))
        if not candidates:
            continue
        target = rng.choice (candidates)
        how = mutate_file (target)
        mutated += 1
        try:
            result = run (project, '--select-all')
            text = result.stdout + result.stderr
            if 'panels built' in text:
                opened += 1
            else:
                refused += 1
            crashed = failed (result)
        except subprocess.TimeoutExpired:
            crashed, text, result = True, 'timeout', None
        if crashed:
            bad += 1
            keep = os.path.join (tempfile.gettempdir (), f'lwe-corrupt-{args.seed}-{round_}')
            shutil.rmtree (keep, ignore_errors=True)
            shutil.copytree (project, keep)
            print (f'FAIL round {round_} scene {sid} {os.path.relpath (target, project)} ({how}) exit {result.returncode if result else "timeout"}: kept in {keep}')
            print (text.strip ().splitlines ()[-3:] if text.strip () else '')
finally:
    shutil.rmtree (work, ignore_errors=True)

print (f'{args.rounds} rounds, {mutated} mutated files, {opened} still opened, {refused} refused with a message: {bad} failures')
sys.exit (1 if bad or not mutated else 0)

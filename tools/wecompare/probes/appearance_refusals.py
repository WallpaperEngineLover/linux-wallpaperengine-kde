#!/usr/bin/env python3
"""appearance_refusals.py <compile_appearances work dir> [work dir]: the appearance keys of a puppet clip as something else than a list of
{frame, value} entries (the case auto_uv_clip with the field replaced), through resourcecompiler64 and `lwe-editor-tool mdl`: either both refuse
the source or the files are byte identical.
"""
import copy
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.environ.get('LWE_EDITOR_TOOL', os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool'))

GOOD = [{"frame": 1, "value": 12}, {"frame": 3, "value": 13}]
MISSING = object()
KEYS = {
    'good': GOOD, 'missing': MISSING, 'null': None, 'empty_object': {}, 'object': {"a": GOOD[0]}, 'number': 5, 'text': 'keys', 'flag': True,
    'empty': [], 'entry_number': [5], 'entry_null': [GOOD[0], None], 'entry_list': [[1, 12]], 'no_frame': [{"value": 12}],
    'no_value': [{"frame": 1}], 'frame_text': [{"frame": "1", "value": 12}], 'frame_float': [{"frame": 1.5, "value": 12}],
    'frame_whole_float': [{"frame": 1.0, "value": 12}], 'frame_negative': [{"frame": -1, "value": 12}], 'frame_big': [{"frame": 900000, "value": 12}],
    'frame_over_32': [{"frame": 1 << 32, "value": 12}], 'value_text': [{"frame": 1, "value": "12"}], 'value_float': [{"frame": 1, "value": 12.5}],
    'value_whole_float': [{"frame": 1, "value": 12.0}], 'value_negative': [{"frame": 1, "value": -1}], 'value_unknown': [{"frame": 1, "value": 77}],
    'value_flag': [{"frame": 1, "value": True}],
    'track_id_float': GOOD, 'group_id_float': GOOD, 'option_id_float': GOOD, 'all_ids_float': GOOD,
    'twice': [GOOD[0], {"frame": 1, "value": 13}], 'unsorted': GOOD[::-1],
}


def main():
    base_dir = os.path.abspath(sys.argv[1])
    work = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else 'appearance_refusals_work')
    base = json.load(open(base_dir + '/models/auto_uv_clip.json'))
    sheet = os.path.join(base_dir, base['puppet']['texture'] + '.png')

    def run(name):
        root = os.path.join(work, name)
        os.makedirs(root + '/models', exist_ok=True)
        shutil.copytree(base_dir + '/materials', root + '/materials', dirs_exist_ok=True)
        source = copy.deepcopy(base)
        for clip in source['animations']:
            for track in clip.get('appearanceselections', []):
                if KEYS[name] is MISSING:
                    track.pop('animation', None)
                else:
                    track['animation'] = KEYS[name]
        for group in source['puppet']['appearancegroups']:
            if name in ('group_id_float', 'all_ids_float'):
                group['id'] = float(group['id'])
            for option in group.get('appearances', group.get('options', [])):
                if name in ('option_id_float', 'all_ids_float'):
                    option['id'] = float(option['id'])
        for clip in source['animations']:
            for track in clip.get('appearanceselections', []):
                if name in ('track_id_float', 'all_ids_float'):
                    track['id'] = float(track['id'])
        path, real, ours = root + '/models/case.json', root + '/we.mdl', root + '/ours.mdl'
        json.dump(source, open(path, 'w'))
        for old in (real, ours):
            if os.path.exists(old):
                os.remove(old)
        we = subprocess.run([COMPILE, 'mdl', path, real], capture_output=True, text=True, env=dict(os.environ, WE_COMPILE_CWD_ROOT='1', WE_WINEDEBUG='+debugstr'))
        our = subprocess.run([TOOL, 'mdl', path, ours, sheet], capture_output=True, text=True)
        has = os.path.exists(real), os.path.exists(ours)
        if has == (False, False):
            said = [line.split('OutputDebugStringA ', 1)[1].strip('"').replace('\\n', '') for line in (we.stdout + we.stderr).splitlines()
                    if 'OutputDebugStringA ' in line]
            theirs = said[-1] if said else ''
            return name, our.returncode == 1, 'both refuse: WE "%s" / ours "%s" (ended with %d)' % (theirs, our.stderr.strip(), our.returncode)
        if has == (True, True):
            same = open(real, 'rb').read() == open(ours, 'rb').read()
            return name, same, 'identical' if same else 'DIFFERENT'
        return name, False, 'only WE compiles it: ' + our.stderr.strip() if has[0] else 'only ours compiles it'

    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        results = list(pool.map(run, KEYS))
    for name, good, text in results:
        print('%-18s %s%s' % (name, '' if good else '!! ', text))
    print('%d of %d agree' % (sum(good for _, good, _ in results), len(results)))


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main()

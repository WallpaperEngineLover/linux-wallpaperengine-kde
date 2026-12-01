#!/usr/bin/env python3
"""For every scene / object / project json key no probe names (inventory.py), which library items use it and how they score against live WE.

    key_evidence.py <scores.json> [<scores.json> ...] [--max 3.0]

`scores.json` is compare.py's output (id -> diff). A key is `covered` when at least two of its users score at or under `--max` (the
whole frame difference after the best matching WE frame, 3 is the line the library pass used for "same picture"), `weak` when one does,
`open` when none do or no user has a score. Prints a table and the ids of the weak and open keys' users, so the next probe can be written
for exactly those.
"""
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import scan  # noqa: E402


def unnamed_keys():
    text = subprocess.run([sys.executable, '-I', HERE + '/inventory.py'], capture_output=True, text=True).stdout
    block = text.split('never named by a probe')[-1]
    line = next(l for l in block.splitlines() if l.startswith('`'))
    return re.findall(r'`(\w+)`', line)


def items_using(keys):
    root = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960')
    users = {k: set() for k in keys}
    patterns = {k: re.compile('"%s"' % re.escape(k)) for k in keys}
    for item in sorted(os.listdir(root)):
        src = scan.Source(os.path.join(root, item))
        try:
            names = src.names()
        except Exception:
            continue
        found = set()
        for name in names:
            if not name.lower().endswith('.json'):
                continue
            data = src.read(name, 4_000_000)
            if not data:
                continue
            text = data.decode('utf-8-sig', errors='replace').lower()
            for k, pat in patterns.items():
                if k not in found and pat.search(text):
                    found.add(k)
        for k in found:
            users[k].add(item)
    return users


def main():
    args = sys.argv[1:]
    limit = 3.0
    if '--max' in args:
        limit = float(args[args.index('--max') + 1])
        del args[args.index('--max'):args.index('--max') + 2]
    scores = {}
    for path in args:
        for item, entry in json.load(open(path)).items():
            if 'diff' in entry:
                scores[item] = min(scores.get(item, 1e9), entry['diff'])
    keys = unnamed_keys()
    users = items_using(keys)
    rows = []
    for k in keys:
        scored = sorted((scores[i], i) for i in users[k] if i in scores)
        good = [s for s in scored if s[0] <= limit]
        state = 'covered' if len(good) >= 2 else 'weak' if good else 'open'
        rows.append((state, k, len(users[k]), len(scored), len(good), scored[:3]))
    for state, k, total, scored, good, best in sorted(rows, key=lambda r: ('covered', 'weak', 'open').index(r[0])):
        print('%-8s %-26s users %3d  scored %3d  <=%.0f: %3d  best %s' % (state, k, total, scored, limit, good, ' '.join('%s:%.1f' % (i, s) for s, i in best)))
    print()
    for state in ('open', 'weak'):
        ids = sorted({i for r in rows if r[0] == state for i in users[r[1]]})
        print(state, 'users:', ' '.join(ids))


if __name__ == '__main__':
    main()

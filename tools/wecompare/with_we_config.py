#!/usr/bin/env python3
"""Runs a command with values of the live rig's WE config.json changed, then puts the file back as it was.

    with_we_config.py [--install we29] general.user.shadows=high [...] -- render_we.py <dir>

A key names a path below every user entry of config.json (`general.user.shadows` sets it for each user); values are
JSON when they parse as JSON, else strings. WE_LIVE_DIR is the rig (default ~/.local/share/we_live).
"""
import json
import os
import shutil
import signal
import subprocess
import sys

args = sys.argv[1:]
install = 'we29'
if args[:1] == ['--install']:
    install, args = args[1], args[2:]
if '--' not in args:
    sys.exit(__doc__)
split = args.index('--')
settings, command = args[:split], args[split + 1:]
path = os.path.join(os.environ.get('WE_LIVE_DIR', os.path.expanduser('~/.local/share/we_live')), install, 'config.json')
backup = path + '.with_we_config'
# a run that was killed left the original there
if os.path.exists(backup):
    shutil.move(backup, path)
shutil.copy2(path, backup)
signal.signal(signal.SIGTERM, lambda number, frame: sys.exit(128 + number))
try:
    config = json.load(open(path))
    for setting in settings:
        key, value = setting.split('=', 1)
        try:
            value = json.loads(value)
        except ValueError:
            pass
        for user, entry in config.items():
            if not isinstance(entry, dict) or 'general' not in entry:
                continue
            node = entry
            parts = key.split('.')
            for part in parts[:-1]:
                node = node.setdefault(part, {})
            node[parts[-1]] = value
    json.dump(config, open(path, 'w'), indent='\t')
    sys.exit(subprocess.run(command).returncode)
finally:
    shutil.move(backup, path)

#!/usr/bin/env python3
"""Lists one image object per puppet model of every packed scene of the library: "<item> <object id> <model json>"
(input for puppet_sweep.sh).   puppet_list.py <scratch dir> > targets.txt"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960')
UNPACK = os.path.dirname(os.path.abspath(__file__)) + '/../../unpack_pkg.py'
scratch = sys.argv[1]
for item in sorted(os.listdir(ROOT)):
    pkg = '%s/%s/scene.pkg' % (ROOT, item)
    if not os.path.exists(pkg):
        continue
    d = tempfile.mkdtemp(dir=scratch)
    try:
        subprocess.run([sys.executable, UNPACK, pkg, d, 'scene.json'], check=True, stdout=-3, stderr=-3)
        scene = json.load(open(d + '/scene.json'))
    except Exception:
        shutil.rmtree(d, ignore_errors=True)
        continue
    seen = set()
    for o in scene.get('objects', []):
        image = o.get('image')
        if not (isinstance(image, str) and image.startswith('models/') and image.endswith('.json')) or 'util/' in image or 'workshop/' in image:
            continue
        subprocess.run([sys.executable, UNPACK, pkg, d, image], stdout=-3, stderr=-3)
        try:
            model = json.load(open('%s/%s' % (d, image)))
        except Exception:
            continue
        if 'puppet' in model and model['puppet'] not in seen:
            seen.add(model['puppet'])
            print(item, o['id'], image)
    shutil.rmtree(d, ignore_errors=True)

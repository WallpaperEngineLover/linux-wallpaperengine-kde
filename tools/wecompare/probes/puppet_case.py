#!/usr/bin/env python3
"""Puppets of the real editor read by ours: nothing may be lost between its source file and Edit Puppet Warp.

    puppet_case.py <project> <work dir> [<puppet source.json> ...]

<project> is a project folder of the real editor with an image layer that has a puppet (models/<name>_puppet.json).
Every further source is a variant of that puppet for the same picture: each gets a layer of its own in a copy of the
project. `lwe-editor --puppet-case` then compiles each source as it is, reads it as warp settings, applies them and
prints how many .mdl bytes differ (both files are kept in the copy, .wanted and .made).
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
EDITOR = os.environ.get('LWE_EDITOR', HERE + '/../../../build/output/lwe-editor')
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    copy = sys.argv[2] + '/project'
    shutil.rmtree(copy, ignore_errors=True)
    shutil.copytree(sys.argv[1], copy)
    scene = json.load(open(copy + '/scene.json'))
    layer = next(o for o in scene['objects'] if 'puppet' in json.load(open(copy + '/' + o.get('image', 'project.json'))))
    model = json.load(open(copy + '/' + layer['image']))
    mdl = copy + '/' + model['puppet']
    top = max(o['id'] for o in scene['objects']) + 1

    for n, source in enumerate(sys.argv[3:]):
        name = os.path.splitext(os.path.basename(source))[0].replace('_puppet', '')
        path = 'models/v%d_%s' % (n, name)
        json.dump(dict(model, puppet=path + '_puppet.mdl'), open('%s/%s.json' % (copy, path), 'w'))
        shutil.copy(source, '%s/%s_puppet.json' % (copy, path))
        shutil.copy(mdl, '%s/%s_puppet.mdl' % (copy, path))
        scene['objects'].append(dict(layer, id=top + n, name=name, image=path + '.json'))
    json.dump(scene, open(copy + '/scene.json', 'w'))

    env = dict(os.environ, QT_QPA_PLATFORM='offscreen')
    env.pop('DISPLAY', None)
    env.pop('WAYLAND_DISPLAY', None)
    sys.exit(subprocess.run([EDITOR, '--assets', ASSETS, '--puppet-case', copy], env=env, timeout=100).returncode)


if __name__ == '__main__':
    main()

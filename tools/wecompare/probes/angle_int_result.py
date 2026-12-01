"""A script on a rad2deg constant that returns a whole number (3598757490's minute hand, `return 300;`).

    angle_int_result.py make <outdir> [value ...]    one scene folder per value, <outdir>/v<value>/3598757490

The clock hand's `angle` is the transform effect's rad2deg constant with `"value": 0` (an integer in the JSON). A script
returning engine.timeOfDay * 24 % 1 * 360 gives a fraction, `return 300` or the exact 270 of 06:45:00 is a whole number:
ours read those as radians (the Int typed default never became a float), live WE draws them in degrees (Windows VM,
`winvm/scene_shot.sh <dir> <png>`: the minute hand at 300 degrees points at 10). Compare the clock face of the frames
(top left, about 230 x 270 pixels): the hand's clock position is the value in degrees / 30. Fixed 2026-11-25.
"""
import json
import os
import shutil
import subprocess
import sys

PKG = '/workspace/SteamLibrary/steamapps/workshop/content/431960/3598757490/scene.pkg'
HERE = os.path.dirname(os.path.abspath(__file__))
UNPACK = os.path.join(HERE, '..', '..', 'unpack_pkg.py')
MINUTE_HAND = 300


def script(number):
    return "'use strict';\nexport function update(value) {\n\treturn %s;\n}\n" % number


def make(out, values):
    base = os.path.join(out, 'base')
    if not os.path.isdir(base):
        os.makedirs(base)
        subprocess.run([sys.executable, '-I', UNPACK, PKG, base], check=True, stdout=subprocess.DEVNULL)
        shutil.copy(os.path.join(os.path.dirname(PKG), 'project.json'), base)
    for value in values:
        target = os.path.join(out, 'v%s' % value, '3598757490')
        if os.path.exists(target):
            shutil.rmtree(target)
        shutil.copytree(base, target)
        path = os.path.join(target, 'scene.json')
        scene = json.load(open(path, encoding='utf-8'))
        constants = scene['objects'][MINUTE_HAND]['effects'][0]['passes'][0]['constantshadervalues']
        constants['angle']['script'] = script(value)
        json.dump(scene, open(path, 'w', encoding='utf-8'))
        print(target)


if __name__ == '__main__' and len(sys.argv) >= 3 and sys.argv[1] == 'make':
    make(sys.argv[2], sys.argv[3:] or ['90', '180', '270', '300', '300.5'])
else:
    print(__doc__)

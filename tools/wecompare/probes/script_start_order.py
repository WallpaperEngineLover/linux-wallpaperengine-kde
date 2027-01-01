#!/usr/bin/env python3
"""Order of module body, init, applyUserProperties, applyGeneralSettings, media events and the first update over several
scripts of one scene, and which camera each call sees.

    script_start_order.py <unpacked 2D scene dir with project.json> <out dir>

Takes three texts and a particle of a real scene (a bare generated one stays black in live WE), e.g. 3842120397. Letters
are the scripts: A, B, L on texts, P on the particle's instanceoverride; b body, i init, u applyUserProperties (with the
number of properties), g applyGeneralSettings, s mediaStatusChanged, t first update, "c" + the camera's eye x. A's init
sets the camera to 0.2, P's applyUserProperties to 0.5. L shows the list.
Live WE 2.9.74: every b, every i (c0.0, then 0.2), every u, g, s, then t with c0.5. 2.8.42 sets the scene's camera after
the inits (they see 2.0) and sends s before u.
"""
import json, os, shutil, sys

BODY = """'use strict';
shared.log = (shared.log || []);
shared.log.push ('NAMEb');
let first = true;
const eye = () => thisScene.getCameraTransforms ().eye.x.toFixed (1);
export function init (value) { shared.log.push ('NAMEi c' + eye ()); SETINIT return value; }
export function applyUserProperties (p) { shared.log.push ('NAMEu c' + eye () + ' ' + Object.keys (p).length); SETAPPLY }
export function applyGeneralSettings (s) { shared.log.push ('NAMEg'); }
export function mediaStatusChanged (e) { shared.log.push ('NAMEs'); }
export function update (value) { if (first) { first = false; shared.log.push ('NAMEt c' + eye ()); } return RESULT; }
"""
LIST = "shared.log.slice (0, 40).join (' | ').replace (/((?:[^|]*\\|){6})/g, '$1\\n')"


def script(name, result='value', init='', apply=''):
    return BODY.replace('NAME', name).replace('RESULT', result).replace('SETINIT', init).replace('SETAPPLY', apply)


def camera(x):
    return f'thisScene.setCameraTransforms ({{eye: new Vec3 ({x}, 0, 10), center: new Vec3 ({x}, 0, 0)}});'


def main():
    base, out = sys.argv[1:3]
    shutil.copytree(base, out)
    for root, _, files in os.walk(out):
        for name in files:
            os.chmod(os.path.join(root, name), 0o644)
    path = os.path.join(out, 'scene.json')
    scene = json.load(open(path, encoding='utf-8-sig'))
    texts = [o for o in scene['objects'] if 'text' in o and 'parent' not in o]
    particles = [o for o in scene['objects'] if 'particle' in o]
    if len(texts) < 3 or not particles or not scene['general'].get('orthogonalprojection'):
        sys.exit('needs a 2D scene with three top level texts and a particle')
    (shown, a, b), particle = texts[:3], particles[-1]
    size = scene['general']['orthogonalprojection']
    for layer, code in ((a, script('A', init=camera(0.2))), (b, script('B'))):
        layer['text'] = {'script': code, 'value': '-'}
        layer['origin'] = '0 90000 0'
    particle.setdefault('instanceoverride', {'id': 90000})['alpha'] = {'script': script('P', apply=camera(0.5)), 'value': 1.0}
    shown['text'] = {'script': script('L', LIST), 'value': '-'}
    shown['origin'] = f"{size['width'] / 2} {size['height'] / 2} 0"
    shown['scale'] = '0.35 0.35 0.35'
    for key in ('effects', 'limitrows', 'limitwidth', 'maxrows'):
        shown.pop(key, None)
    json.dump(scene, open(path, 'w'))


if __name__ == '__main__':
    main()

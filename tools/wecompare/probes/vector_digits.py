#!/usr/bin/env python3
"""How many digits a decimal vector has when a script turns it into text, by where the script got it.

    vector_digits.py <unpacked 2D scene dir with project.json> <out dir>

Takes the first top level text of a real scene (like script_start_order.py, e.g. 3842120397) and lists: the user colour handed to
applyUserProperties, the same colour bound to a script property, the layer's own origin / color / scale, the value update () gets,
a number property and a float setting of the scene.
"""
import json, os, shutil, sys

CODE = """'use strict';
export var scriptProperties = createScriptProperties ()
    .addColor ({ name: 'tone', label: 'tone', value: new Vec3 (0.1, 0.2, 0.3) })
    .addSlider ({ name: 'amount', label: 'amount', value: 0.42353, min: 0, max: 1, integer: false }).finish ();
let user = '-', slider = '-';
export function applyUserProperties (p) {
    if (p.probecolor) user = typeof p.probecolor + ' ' + p.probecolor;
    if (p.probeslider !== undefined) slider = typeof p.probeslider + ' ' + p.probeslider;
}
export function update (value) {
    return ['user color ' + user, 'user slider ' + slider, 'script color ' + scriptProperties.tone, 'script slider ' + scriptProperties.amount,
        'layer color ' + thisLayer.color, 'layer scale ' + thisLayer.scale, 'layer alpha ' + thisLayer.alpha,
        'scene clear ' + thisScene.clearcolor, 'new Vec3 ' + new Vec3 (0.42353, 0.1, 0.2), 'json ' + JSON.stringify (thisLayer.color)].join ('\\n');
}
"""


def main():
    base, out = sys.argv[1:3]
    shutil.copytree(base, out)
    for root, _, files in os.walk(out):
        for name in files:
            os.chmod(os.path.join(root, name), 0o644)
    path, project = os.path.join(out, 'scene.json'), os.path.join(out, 'project.json')
    scene, info = (json.load(open(p, encoding='utf-8-sig')) for p in (path, project))
    info['general'].setdefault('properties', {}).update({
        'probecolor': {'type': 'color', 'value': '0.42353 0.51373 0.63529', 'text': 'c', 'order': 900},
        'probeslider': {'type': 'slider', 'value': 0.42353, 'min': 0, 'max': 1, 'fraction': True, 'text': 's', 'order': 901}})
    text = next(o for o in scene['objects'] if 'text' in o and 'parent' not in o)
    size = scene['general']['orthogonalprojection']
    text.update(text={'script': CODE, 'value': '-', 'scriptproperties': {'tone': {'user': 'probecolor', 'value': '0.1 0.2 0.3'}, 'amount': 0.42353}},
                origin=f"{size['width'] / 2} {size['height'] / 2} 0", scale='0.35 0.35 0.35', color='0.02353 0.11373 0.23529', alpha=0.95353)
    scene['general']['clearcolor'] = '0.42353 0.51373 0.63529'
    for key in ('effects', 'limitrows', 'limitwidth', 'maxrows'):
        text.pop(key, None)
    json.dump(scene, open(path, 'w'))
    json.dump(info, open(project, 'w'))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""engine.animate (WE 2.9) on a layer of Knight's background: alpha with easing, a Vec3 through a getter / setter pair
with a delay, a running animation taken over by a second one, the stop function's then() and the refused options.
The script logs "ANIM ..." lines (ours: LWE_SCRIPT_LOG=1; live WE: its log / editor console).

    engine_animate.py make <outdir>
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = "\n'use strict';\nlet log = [];\nexport function init() {\n  const stop = engine.animate(thisLayer, 'alpha', 0, 1, { seconds: 0.3, easing: 'easeInOut', onComplete: () => console.log('ANIM alpha done', thisLayer.alpha.toFixed(3)) });\n  console.log('ANIM type', typeof stop, typeof stop.then, stop.then(() => console.log('ANIM then ran')) === stop);\n  let v = new Vec3(0, 0, 0);\n  engine.animate(() => v, (x) => { v = x; }, new Vec3(10, 20, 30), { milliseconds: 150, delayseconds: 0.1, onComplete: () => console.log('ANIM vec done', v.x, v.y, v.z) });\n  const c = engine.animate(thisLayer, 'origin', new Vec3(960, 540, 0), { seconds: 10, onCancelled: () => console.log('ANIM origin cancelled') });\n  engine.animate(thisLayer, 'origin', new Vec3(900, 500, 0), { seconds: 0.25, onComplete: () => console.log('ANIM origin2 done', thisLayer.origin.x) });\n  for (const bad of [() => engine.animate(thisLayer, 'alpha', 1, {}), () => engine.animate(thisLayer, 'alpha', 1, { seconds: -1 }), () => engine.animate(thisLayer, 'alpha', 1, { seconds: 1, easing: 'bounce' }), () => engine.animate(thisLayer, 'alpha', 'x', { seconds: 1 })]) {\n    try { bad(); console.log('ANIM no throw'); } catch (e) { console.log('ANIM threw', e.message); }\n  }\n}\nexport function update(value) {\n  log.push(1); if (log.length % 10 == 0) console.log('ANIM at', log.length, engine.runtime.toFixed(2), engine.frametime.toFixed(3), thisLayer.alpha.toFixed(3));\n  return value;\n}\n"


def make(out):
    subprocess.run([sys.executable, HERE + '/material_blending.py', 'make', out, '--no-tiles'], check=True)
    scene = json.load(open(out + '/scene.json'))
    scene['objects'] = scene['objects'][:1]
    scene['objects'][0]['alpha'] = {"script": SCRIPT, "value": 1.0}
    json.dump(scene, open(out + '/scene.json', 'w'), indent=1)
    project = json.load(open(out + '/project.json'))
    project['title'] = 'engine animate'
    json.dump(project, open(out + '/project.json', 'w'))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        print(__doc__)

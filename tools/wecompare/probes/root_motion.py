#!/usr/bin/env python3
"""WE 2.9 root motion of a 3D model: a two bone chain whose root walks 3 units along x in one second, compiled by the real
resourcecompiler64 with a clip that names the root as its root motion bone ("motionflags" 2048 = along x). The model
plays the clip in a loop on an animation layer; with "rootmotion" off and on. A script prints, once a second, the
object's origin and rootMotionDeltaTranslation, and the model's place on screen says whether the root was pulled back.

    root_motion.py make <outdir> off|on|flags=<n>|machine-off|machine-on|reverse|fast|jump|half|below|turned|turn|
                                 turnfast|child|crossfade|blend

`reverse`: rate -1. `fast`: rate 40, so that a frame can pass a whole lap. `jump`: setFrame(0) twice a second. `half`: the
layer at half weight. `below`: a layer at 0.25 without root motion above it. `turned`: the object turned and scaled.
`turn` / `turnfast`: the root turns 300 degrees about y a second instead of walking. `child`: the second bone is the root
motion bone, its parent turned and scaled. `crossfade`: a machine goes over from walking along x to walking along y in
0.8 s (easing t * t), the sums start with the request. `blend`: a 1D blend of both, 0.75 to 0.25. All but the first five print sums per second of playing.

`machine-*`: the same clip as the only state of a state machine that loops on itself, played by a machine layer.
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel as cs  # noqa: E402
from state_machine import blend_layer, state, transition  # noqa: E402

SCRIPT = """
'use strict';
const log = [];
let t0 = null, next = 0;
export function update(value) {
  const now = engine.runtime;
  if (t0 === null) t0 = now;
  const t = now - t0;
  if (t >= next && log.length < 20) {
    const d = thisLayer.rootMotionDeltaTranslation;
    const o = thisLayer.origin;
    log.push(t.toFixed(2) + ' o ' + o.x.toFixed(1) + ' ' + o.y.toFixed(1) + ' d ' + (d ? d.x.toFixed(3) + ' ' + d.y.toFixed(3) + ' ' + d.z.toFixed(3) : 'none') + ' yaw ' + thisLayer.rootMotionDeltaYaw);
    next += 0.25;
  }
  shared.lines = log;
  return value;
}
"""
SUMS = """
'use strict';
const log = [];
let t0 = null, next = 1, lastJump = 0, x = 0, y = 0, z = 0, yaw = 0;
export function update(value) {
  const now = engine.runtime;
  const d = thisLayer.rootMotionDeltaTranslation;
  if (t0 === null) t0 = now;
  else if (d) { x += d.x; y += d.y; z += d.z; yaw += thisLayer.rootMotionDeltaYaw; }
  const t = now - t0;
  if (JUMP && t - lastJump >= 0.5) { lastJump += 0.5; thisLayer.getAnimationLayer(0).setFrame(0); }
  if (t >= next && log.length < 8) {
    const o = thisLayer.origin, a = thisLayer.angles;
    log.push('d/s ' + [x, y, z, yaw].map(v => (v / t).toFixed(PLACES)).join(' '));
    log.push('moved ' + [o.x - 700, o.y - 500, o.z].map(v => (v / t).toFixed(PLACES)).join(' '));
    next += STEP;
  }
  shared.lines = log;
  return value;
}
"""
TEXT = """
'use strict';
export function update(value) { return (shared.lines && shared.lines[%d]) || '-'; }
"""


SUMMED = ('reverse', 'fast', 'jump', 'half', 'below', 'turned', 'turn', 'turnfast', 'child', 'crossfade', 'blend')
FADE = """
'use strict';
const log = [];
let t0 = null, asked = null, next = 0.3, x = 0, y = 0, end = 0;
export function update(value) {
  const now = engine.runtime, d = thisLayer.rootMotionDeltaTranslation;
  if (t0 === null) t0 = now;
  if (asked !== null && d) { x += d.x; y += d.y; }
  if (asked === null && now - t0 >= 1.3) { asked = now; thisLayer.getAnimationLayer(0).requestTarget('strafe'); }
  const t = asked === null ? 0 : now - asked;
  if (asked !== null && t >= next && log.length < 8) {
    // over once the fade is: what the first walk still gave, what the second one lost
    log.push((t > 0.9 ? 'after' : 'during') + ' x ' + x.toFixed(1) + ' y ' + (y - 200 * t).toFixed(1));
    next += 0.7;
  }
  shared.lines = log;
  return value;
}
"""
TURN = [(k / 6, 0, 50 * k, 0) for k in range(7)]


def compile_model(out, flags, machine=False, case=''):
    walk = {'b0': {'T': [(0, 0, 0, 0), (0.5, 1.5, 0, 0), (1, 3, 0, 0)]}, 'b1': {'R': cs.spin(2, 30, 3, 1.0)}}
    bone = 'b0'
    if case.startswith('turn') and case != 'turned':
        walk = {'b0': {'R': TURN}}
    elif case == 'child':
        bone = 'b1'
        walk = {'b0': {'R': [(0, 0, 0, 30), (1, 0, 0, 30)], 'S': [(0, 2, 2, 2), (1, 2, 2, 2)]},
                'b1': {'T': [(0, 0, 1, 0), (0.5, 0.5, 1, 0), (1, 1, 1, 0)]}}
    anims = {'walk': walk, 'still': {'b1': {'R': cs.spin(2, 10, 3, 1.0)}},
             'strafe': {'b0': {'T': [(0, 0, 0, 0), (0.25, 0, 0.5, 0), (0.5, 0, 1, 0)]}}}
    scene = cs.strip_scene(cs.chain(2), anims, fps=6)
    editor = {"clips": [{"id": 5, "name": "rm", "animation": "walk", "start": 0, "end": 30, "rootmotion": bone,
                         "motionflags": flags}, {"id": 6, "name": "still", "animation": "still", "start": 0, "end": 30}]}
    if case in ('crossfade', 'blend'):
        editor["clips"].append({"id": 7, "name": "strafe", "animation": "strafe", "start": 0, "end": 15, "rootmotion": bone,
                                "motionflags": 4096})
    if case == 'blend':
        editor["blendanimationparameters"] = [{"id": "500", "name": "x", "default": 0.25, "minimum": 0, "maximum": 1}]
        editor["blendanimations"] = [{"id": "600", "name": "line", "type": 0, "parameters": ["500"],
                                      "samples": [{"animation": "5", "threshold": 0}, {"animation": "7", "threshold": 1}]}]
    if case == 'crossfade':
        editor["animationstatemachines"] = [{
            "id": "100", "name": "main", "defaulttarget": "300",
            "states": [state(101, "walk", "5"), state(102, "strafe", "7")],
            "transitions": [transition(201, [101], 101), transition(202, [102], 102),
                            transition(203, [101], 102, target="301", blend=0.8, flags=32)],
            "targets": [{"id": "300", "name": "start", "entrystate": "101"}, {"id": "301", "name": "strafe", "entrystate": "102"}]}]
    if machine:
        editor["animationstatemachines"] = [{
            "id": "100", "name": "main", "defaulttarget": "300",
            "states": [{"id": "101", "name": "walk", "source": "5", "playbackrate": 1.0, "minimumadditionalrepetitions": 0,
                        "maximumadditionalrepetitions": 0, "flags": 0, "entryevents": [], "exitevents": []}],
            "transitions": [{"id": "201", "sources": ["101"], "target": None, "destination": "101", "blendduration": 0.0,
                             "weight": 1, "flags": 0, "exitoffset": 0, "exitmarker": "", "destinationoffset": 0}],
            "targets": [{"id": "300", "name": "start", "entrystate": "101"}]}]
    cs.compile_scene(out, 'rm', scene, {"normals": True, "tangentspace": True, "skinning": True, "editor": editor})


def make(out, case):
    flags = int(case.split('=')[1]) if case.startswith('flags=') else 2048
    os.makedirs(out + '/fonts', exist_ok=True)
    os.makedirs(out + '/materials/models/rm', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    subprocess.run(['cp', assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf'], check=True)
    machine = case.startswith('machine')
    if case in ('turn', 'turnfast'):
        flags = 0x8000
    elif case == 'child':
        flags = 0x1800
    compile_model(out, flags, machine, case)
    json.dump({"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "generic4", "textures": ["util/white", None]}]},
              open(out + '/materials/models/rm/mat.json', 'w'))
    json.dump({"file": "scene.json", "type": "scene", "title": "root motion " + case, "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    layer = {"additive": False, "animation": 5, "blend": 1.0, "blendin": False, "blendout": False, "blendtime": 0.5,
             "id": 81, "name": "walk", "rate": 1.0, "visible": True}
    if machine or case == 'crossfade':
        layer.pop('animation')
        layer['statemachine'] = 100
    if case == 'blend':
        layer.pop('animation')
        layer |= blend_layer(600, [(500, 0.25)])
    layer['rate'] = {'reverse': -1.0, 'fast': 40.0, 'turnfast': 20.0}.get(case, 1.0)
    layer['blend'] = 0.5 if case == 'half' else 1.0
    layers = [layer]
    if case == 'below':
        layers.append({**layer, "animation": 6, "blend": 0.25, "id": 82, "name": "still"})
    script = SCRIPT
    if case in SUMMED:
        places = '1' if case in ('fast', 'turnfast') else '2'
        script = SUMS.replace('JUMP', str(case == 'jump').lower()).replace('PLACES', places).replace('STEP', '0.7' if case == 'blend' else '1')
    if case == 'crossfade':
        script = FADE
    objects = [{"id": 1, "name": "img", "image": "models/util/solidlayer.json", "size": "1920 1080", "origin": "960 540 0",
                "color": "0.05 0.05 0.08", "alpha": 1.0, "visible": True},
               {"id": 80, "name": "mdl", "model": "models/rm.mdl", "origin": "700 500 0", "scale": "50 100 100" if case == 'turned' else "100 100 100",
                "angles": "0 0 0.5" if case == 'turned' else "0 0 0", "locktransforms": False, "parallaxDepth": "0 0", "perspective": False,
                "rootmotion": case in ('on', 'machine-on') or case.startswith('flags=') or case in SUMMED,
                "visible": {"script": script, "value": True}, "animationlayers": layers}]
    for i in range(20):
        objects.append({"id": 30 + i, "name": "out%d" % i, "origin": "10 %d 0" % (1060 - i * 38), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": {"script": TEXT % i, "value": "-"},
                        "font": "fonts/mono.ttf", "pointsize": 6.5, "color": "1 1 1", "alpha": 1.0,
                        "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "1500 36"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False, "ambientcolor": "0.2 0.2 0.2", "skylightcolor": "0.3 0.3 0.3"},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

#!/usr/bin/env python3
"""WE 2.9 model animation state machines in live WE and in this engine: a three bone strip compiled by the real
resourcecompiler64.exe (sm_compile.py's rig, clips 'a' and 'b' of 0.5 s at 30 fps) with a machine in its model json, put
in a scene as a 3D model layer whose animation layer plays the machine. The layer's script logs, until 2.5 s of scene
time, every state / target change with the time the state was entered (time - frame / fps / playback rate, so frame
timing does not matter), the animation events and what the script calls answer, one text line each.

    state_machine.py make <outdir> <variant>
    state_machine.py variants

Render with render_we.py and render_ours.sh (see api_cases.py), compare with line_diff.py. Needs the WineHQ 11.0 rig
for the compiler (we_compile.sh).
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel as cs  # noqa: E402

RATES = {'A': 1, 'B': 1, 'C': 2}


def state(sid, name, source, flags=0, rate=1.0, reps=(0, 0), entry=(), exits=()):
    return {"id": str(sid), "name": name, "source": source, "playbackrate": rate, "minimumadditionalrepetitions": reps[0],
            "maximumadditionalrepetitions": reps[1], "flags": flags, "entryevents": [{"name": n} for n in entry],
            "exitevents": [{"name": n} for n in exits]}


def transition(tid, sources, destination, target=None, blend=0.0, flags=0, **extra):
    t = {"id": str(tid), "sources": [str(s) for s in sources], "target": target, "destination": str(destination),
         "blendduration": blend, "weight": 1, "flags": flags, "exitoffset": 0, "exitmarker": "", "destinationoffset": 0}
    t.update(extra)
    return t


def machine(transitions, states=None, defaulttarget="300"):
    states = states or [state(101, "A", "1", reps=(1, 1), entry=("inA",)), state(102, "B", "2", exits=("outB",)),
                        state(103, "C", "1", rate=2.0)]
    return [{"id": "100", "name": "main", "defaulttarget": defaulttarget, "states": states, "transitions": transitions,
             "targets": [{"id": "300", "name": "start", "entrystate": "101"},
                         {"id": "301", "name": "toC", "entrystate": "103"}]}]


def still(bone, degrees):
    return {bone: {'R': [(0, 0, 0, degrees), (0.5, 0, 0, degrees)]}}


# still poses for the picture variants: b1 bent +60 / -60 degrees about z, b2 bent +90
STILLS = {'a': still('b1', 60), 'b': still('b1', -60), 'c': still('b2', 90)}


def blend_block(blends, value):
    return {"blendanimationparameters": [{"id": "500", "name": "x", "default": 0.5, "minimum": 0, "maximum": 1},
                                         {"id": "501", "name": "y", "default": 0.5, "minimum": 0, "maximum": 1}],
            "blendanimations": blends, "animationstatemachines": []}


def blend_layer(blend, values):
    return {"blendanimation": blend, "rate": 0.0, "parameters": [{"id": i, "value": v} for i, v in values]}


# A plays twice (one repetition) and goes on to B by itself; C loops by itself
BASE = [transition(201, [101], 102, blend=0.3), transition(204, [103], 103)]

VARIANTS = {
    # queued at 0.75 s while A has no way to C: waits, B takes it at the end of its cycle (exit timing 1)
    'queued': (machine(BASE + [transition(202, [102], 103, target="301", blend=0.2, flags=1),
                               transition(203, [102], 101, blend=0.25, flags=64)]), "l.requestTarget('toC')"),
    # forced: jumps to C's entry at once
    'forced': (machine(BASE + [transition(203, [102], 101)]), "l.requestTarget('toC', {policy: 'force', blend: 0.1})"),
    # immediate exit (timing 0) with a normalized destination start of 0.5
    'immediate': (machine(BASE + [transition(205, [101], 103, target="301", flags=0x200, destinationoffset=0.5)]),
                  "l.requestTarget('toC')"),
    # fixed source time exit at 0.2 s of A's clip
    'fixed': (machine(BASE + [transition(205, [101], 103, target="301", flags=16, exitoffset=0.2)]),
              "l.requestTarget('toC')"),
    # what the calls answer: bad options, unknown targets, the available targets
    'calls': (machine(BASE + [transition(202, [102], 103, target="301", flags=1)]),
              "[l.requestTarget('nope'), l.requestTarget('toC', {policy: 'x'}), l.requestTarget('toC', {blend: -1}),"
              " l.requestTarget('toC', 5), String(l.getAvailableTargetRequests()), String(l.getAvailableTargetRequests('start')),"
              " String(l.getAvailableTargetRequests('toC')), l.resetBlendParameters()].join(' ')"),
    # fps / frameCount / duration of the state it is in: A (0.5 s) goes on to B (1 s) before the question
    'getters': dict(block=machine(BASE, states=[state(101, "A", "1"), state(102, "B", "2"), state(103, "C", "1", rate=2.0)]),
                    anims={'a': {'b1': {'R': cs.spin(2, 40, 3, 0.5)}}, 'b': {'b2': {'R': cs.spin(0, -60, 3, 1.0)}}},
                    call="[l.getState(), l.fps.toFixed(2), l.frameCount, l.duration.toFixed(3)].join(' ')"),
    # stop and play in A's second round: its repetition is drawn again, B comes one cycle later
    'restart': (machine(BASE), "(l.stop(), l.play(), l.isPlaying())"),
    # a request leaves the frame alone that setFrame chose right before it, one that is refused too
    'setframe': (machine(BASE + [transition(202, [102], 103, target="301", flags=1)]),
                 "(l.setFrame(10), l.requestTarget('nope'), l.requestTarget('toC'), l.getFrame().toFixed(2))"),
    # pictures: a 1D blend at a quarter (still clips, rate 0), a 2D blend inside its triangle and outside it, a machine
    # paused halfway through a smoothstep crossfade
    'blend1d': dict(block=blend_block([{"id": "600", "name": "line", "type": 0, "parameters": ["500"],
                                        "samples": [{"animation": "1", "threshold": 0}, {"animation": "2", "threshold": 1}]}], 0),
                    anims=STILLS, layer=blend_layer(600, [(500, 0.25)]),
                    call="[l.getBlendParameter('x'), l.getBlendParameter('500'), l.setBlendParameter('x', 7), l.getBlendParameter('x'),"
                         " l.resetBlendParameter('x'), l.getBlendParameter('x'), l.setBlendParameter('x', 0.25)].join(' ')"),
    'blend2d': dict(block=blend_block([{"id": "601", "name": "plane", "type": 1, "parameters": ["500", "501"],
                                        "samples": [{"animation": "1", "x": 0, "y": 0}, {"animation": "2", "x": 1, "y": 0},
                                                    {"animation": "3", "x": 0, "y": 1}]}], 0),
                    anims=STILLS, layer=blend_layer(601, [(500, 0.2), (501, 0.3)]), call="l.getBlendParameter('y')"),
    'blend2dout': dict(block=blend_block([{"id": "601", "name": "plane", "type": 1, "parameters": ["500", "501"],
                                           "samples": [{"animation": "1", "x": 0, "y": 0}, {"animation": "2", "x": 1, "y": 0},
                                                       {"animation": "3", "x": 0, "y": 1}]}], 0),
                       anims=STILLS, layer=blend_layer(601, [(500, 0.9), (501, 0.9)]), call="l.getBlendParameter('y')"),
    'fade': dict(block=machine([transition(202, [101], 102, target="301", blend=1.0, flags=128)],
                               states=[state(101, "A", "1"), state(102, "B", "2"), state(103, "C", "3")]),
                 anims=STILLS, call="l.requestTarget('toC')", pause=0.85),
    # halfway through a slow linear crossfade from a blend of two far apart poses to a third one: every state's clips
    # are normalised before the two states are mixed
    'fadeblend': dict(block=blend_block([{"id": "600", "name": "line", "type": 0, "parameters": ["500"],
                                          "samples": [{"animation": "1", "threshold": 0}, {"animation": "2", "threshold": 1}]}], 0)
                      | {"animationstatemachines": machine([transition(202, [101], 103, target="301", blend=8.0)],
                                                           states=[state(101, "A", "600", flags=2), state(103, "C", "3")])},
                      anims={'a': still('b1', -20), 'b': still('b1', 150), 'c': still('b1', -20)},
                      call="l.requestTarget('toC')", pause=4.75),
    # an additive blend over a bent pose, its clips move different bones: a bone one of them leaves alone adds nothing for it
    'addpart': dict(block=blend_block([{"id": "600", "name": "line", "type": 0, "parameters": ["500"],
                                        "samples": [{"animation": "1", "threshold": 0}, {"animation": "2", "threshold": 1}]}], 0),
                    anims={'a': still('b1', 40), 'b': still('b2', 60), 'c': still('b1', 70)},
                    layer=blend_layer(600, [(500, 0.5)]) | {"additive": True}, under=3, call="l.getBlendParameter('x')"),
}

SCRIPT = """
'use strict';
const log = [];
let t0 = null, last = '', asked = false, done = false;
const rates = %s;
export function update(value) {
  const l = thisLayer.getAnimationLayer(%d);
  if (!l) { shared.lines = ['no layer']; return value; }
  if (t0 === null) t0 = engine.runtime;
  const t = engine.runtime - t0;
  if (!done) {
    if (!asked && t >= 0.75) { asked = true; let r; try { r = %s; } catch (e) { r = 'THROW ' + e.message; } log.push('req ' + r); }
    if (%s && t >= %s && l.isPlaying()) { l.pause(); log.push('paused ' + (l.getFrame() / l.fps).toFixed(4)); }
    const s = l.getState() + '/' + l.getTarget();
    if (s !== last) {
      const entered = t - l.getFrame() / l.fps / (rates[l.getState()] || 1);
      log.push((Math.abs(entered) < 0.005 ? 0 : entered).toFixed(2) + ' ' + s);
      last = s;
    }
    if (t >= %s) done = true;
  }
  shared.lines = log.slice(0, 26);
  return value;
}
export function animationEvent(event, value) {
  if (!done) log.push('ev ' + (event && event.name !== undefined ? event.name : String(event)));
}
"""

TEXT = """
'use strict';
export function update(value) { return (shared.lines && shared.lines[%d]) || '-'; }
"""


def compile_model(out, name, block, anims=None):
    anims = anims or {'a': {'b1': {'R': cs.spin(2, 40, 3, 0.5)}}, 'b': {'b2': {'R': cs.spin(0, -60, 3, 0.5)}}}
    scene = cs.strip_scene(cs.chain(3), anims)
    editor = block if isinstance(block, dict) else {"animationstatemachines": block}
    cs.compile_scene(out, name, scene, {"normals": True, "tangentspace": True, "skinning": True, "editor": editor})


def make(out, variant):
    spec = VARIANTS[variant]
    spec = spec if isinstance(spec, dict) else {'block': spec[0], 'call': spec[1]}
    block, call = spec['block'], spec['call']
    layer = {"additive": False, "statemachine": 100, "blend": 1.0, "blendin": False, "blendout": False, "blendtime": 0.5,
             "id": 81, "name": "machine", "rate": 1.0, "visible": True}
    if 'layer' in spec:
        layer.pop('statemachine')
        layer.update(spec['layer'])
    layers = [layer]
    if 'under' in spec:
        layers.insert(0, {"additive": False, "animation": spec['under'], "blend": 1.0, "blendin": False, "blendout": False,
                          "blendtime": 0.5, "id": 82, "name": "under", "rate": 0.0, "visible": True})
    os.makedirs(out + '/fonts', exist_ok=True)
    os.makedirs(out + '/materials/models/sm', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    subprocess.run(['cp', assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf'], check=True)
    compile_model(out, 'sm', block, spec.get('anims'))
    json.dump({"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "generic4", "textures": ["util/white", None]}]},
              open(out + '/materials/models/sm/mat.json', 'w'))
    json.dump({"file": "scene.json", "type": "scene", "title": "sm " + variant, "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    solid = "models/util/solidlayer.json"
    objects = [{"id": 1, "name": "img", "image": solid, "size": "1920 1080", "origin": "960 540 0",
                "color": "0.05 0.05 0.08", "alpha": 1.0, "visible": True},
               {"id": 90, "name": "mark", "origin": "1500 540 0", "visible": True, "text": "WE", "font": "fonts/mono.ttf",
                "pointsize": 140.0, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left", "verticalalign": "center",
                "padding": 0, "size": "500 300"},
               {"id": 80, "name": "mdl", "model": "models/sm.mdl", "origin": "1400 200 0", "scale": "100 100 100",
                "angles": "0 0 0", "locktransforms": False, "parallaxDepth": "0 0", "perspective": False,
                "visible": {"script": SCRIPT % (json.dumps(RATES), 1 if 'under' in spec else 0, call,
                                                'true' if 'pause' in spec else 'false', spec.get('pause', 0),
                                                max(2.5, spec.get('pause', 0) + 0.5)), "value": True},
                "animationlayers": layers}]
    for i in range(26):
        objects.append({"id": 30 + i, "name": "out%d" % i, "origin": "10 %d 0" % (1060 - i * 38), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": {"script": TEXT % i, "value": "-"},
                        "font": "fonts/mono.ttf", "pointsize": 6.5, "color": "1 1 1", "alpha": 1.0,
                        "horizontalalign": "left", "verticalalign": "center", "padding": 0, "size": "1500 36"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False, "ambientcolor": "0.2 0.2 0.2", "skylightcolor": "0.3 0.3 0.3"},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if sys.argv[1:2] == ['variants']:
        print('\n'.join(VARIANTS))
    elif len(sys.argv) == 4 and sys.argv[1] == 'make' and sys.argv[3] in VARIANTS:
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

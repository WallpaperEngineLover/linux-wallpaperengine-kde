#!/usr/bin/env python3
"""Compile a small rigged FBX with WE 2.9 animation state machines through the real resourcecompiler64.exe (WineHQ 11.0 rig,
see we_compile.sh), to decode how MDLV0026 / MDLA0007 store the machines. Animations of the FBX: 'a' (id 1) and 'b' (id 2).

    sm_compile.py <work dir> <name> <machines json file | -> [top|editor]

The machines file holds the list WE's editor keeps in animationstatemachines.authored, which the compiler reads as
 editor.animationstatemachines (an array) (states, transitions, targets,
defaulttarget; ids as strings). An object instead of the list is put there whole, for blendanimations /
blendanimationparameters next to the machines. Writes <work>/<name>.mdl and prints the compiler's output.
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel as cs  # noqa: E402
import skel_fbx  # noqa: E402


def main():
    work, name, machines = sys.argv[1], sys.argv[2], sys.argv[3]
    where = sys.argv[4] if len(sys.argv) > 4 else 'editor'
    scene = cs.strip_scene(cs.chain(3), {'a': {'b1': {'R': cs.spin(2, 40)}}, 'b': {'b2': {'R': cs.spin(0, -60, 4, 2.0)}}})
    folder = os.path.join(work, 'models', name)
    os.makedirs(folder, exist_ok=True)
    fbx = os.path.join(folder, name + '.fbx')
    open(fbx, 'wb').write(skel_fbx.build(scene, binary=True))
    model = {"normals": True, "tangentspace": True, "skinning": True}
    if machines != '-':
        block = json.load(open(machines))
        if isinstance(block, list):
            block = {"animationstatemachines": block}
        if where == 'top':
            model.update(block)
        else:
            model["editor"] = block
    json.dump(model, open(os.path.join(folder, name + '.json'), 'w'))
    out = os.path.join(work, name + '.mdl')
    if os.path.exists(out):
        os.unlink(out)
    result = subprocess.run([cs.COMPILE, 'mdl', fbx, out], capture_output=True, text=True, env=cs.ENV, timeout=300)
    print(result.stdout.strip()[-1500:], result.stderr.strip()[-500:])
    print('size', os.path.getsize(out) if os.path.exists(out) else 'none')


if __name__ == '__main__':
    main()

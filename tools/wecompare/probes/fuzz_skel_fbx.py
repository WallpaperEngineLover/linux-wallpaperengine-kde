#!/usr/bin/env python3
"""fuzz_skel_fbx.py [rounds] [seed]: random byte changes in generated skeletal FBX files (binary and ASCII) through lwe-editor-tool skelmdl; the
import has to finish or refuse with a message (exit 0 or 1), never crash or hang."""
import os
import random
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel  # noqa: E402
import skel_fbx  # noqa: E402

TOOL = compile_skel.TOOL


def main():
    rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 200
    rng = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 1)
    table = compile_skel.cases()
    names = ['base', 'tree', 'rigid_root', 'textured', 'offsets', 'two_skinned']
    sources = []
    for name in names:
        for binary in (True, False):
            scene = dict(table[name])
            scene.pop('noskin', None)
            sources.append((name, bytearray(skel_fbx.build(scene, binary=binary))))
    bad = ok = refused = 0
    with tempfile.TemporaryDirectory() as work:
        for i in range(rounds):
            name, data = rng.choice(sources)
            data = bytearray(data)
            for _ in range(rng.randint(1, 8)):
                at = rng.randrange(len(data))
                mode = rng.random()
                if mode < 0.6:
                    data[at] = rng.randrange(256)
                elif mode < 0.8:
                    del data[at:at + rng.randint(1, 12)]
                else:
                    data[at:at] = bytes(rng.randrange(256) for _ in range(rng.randint(1, 12)))
            path = os.path.join(work, 'case.fbx')
            open(path, 'wb').write(data)
            try:
                r = subprocess.run([TOOL, 'skelmdl', path, os.path.join(work, 'out.mdl'), 'materials/models/x'], capture_output=True, timeout=20)
            except subprocess.TimeoutExpired:
                print('round %d (%s): timeout' % (i, name))
                open('/tmp/fuzz_skel_%d.fbx' % i, 'wb').write(data)
                bad += 1
                continue
            if r.returncode in (0, 1):
                ok += r.returncode == 0
                refused += r.returncode == 1
            else:
                print('round %d (%s): exit %d' % (i, name, r.returncode))
                open('/tmp/fuzz_skel_%d.fbx' % i, 'wb').write(data)
                bad += 1
    print('%d rounds: %d compiled, %d refused with a message, %d crashed or hung' % (rounds, ok, refused, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())

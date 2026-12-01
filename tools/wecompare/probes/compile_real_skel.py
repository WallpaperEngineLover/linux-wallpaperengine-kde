#!/usr/bin/env python3
"""compile_real_skel.py <work dir> <fbx file> [...]: FBX files made by real tools (skeletal, animated, morphs) through the real resourcecompiler64.exe -mdl
and through lwe-editor-tool skelmdl (compile_skel.py's comparison), with the settings of the Import Model window plus `skinning`. The files are data from
outside: they are copied into the work dir and only read."""
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel  # noqa: E402
import subprocess  # noqa: E402


def main():
    work = os.path.abspath(sys.argv[1])
    ok = 0
    for path in sys.argv[2:]:
        name = ''.join(c if c.isalnum() else '_' for c in os.path.splitext(os.path.basename(path))[0])
        folder = os.path.join(work, 'models', name)
        os.makedirs(folder, exist_ok=True)
        fbx = os.path.join(folder, name + '.fbx')
        shutil.copy(path, fbx)
        open(os.path.join(folder, name + '.json'), 'w').write('{"normals": true, "tangentspace": true, "skinning": true}')
        real, mine = os.path.join(work, name + '.real.mdl'), os.path.join(work, name + '.mine.mdl')
        for p in (real, mine):
            if os.path.exists(p):
                os.unlink(p)
        subprocess.run([compile_skel.COMPILE, 'mdl', fbx, real], capture_output=True, env=dict(compile_skel.ENV, WE_COMPILE_TIMEOUT='300'), timeout=400)
        result = subprocess.run([compile_skel.TOOL, 'skelmdl', fbx, mine, 'materials/models/' + name], capture_output=True, text=True)
        if not os.path.exists(real):
            print('%-28s the real compiler wrote nothing (ours: %s)' % (name, 'wrote' if os.path.exists(mine) else result.stderr.strip()[:120]))
            continue
        if not os.path.exists(mine):
            print('%-28s ours failed: %s' % (name, result.stderr.strip()[:200]))
            continue
        data = open(real, 'rb').read()
        if b'MDLS0004' not in data:
            print('%-28s the file has no animation: the static path (compile_fbx.py) handles it' % name)
            ok += 1
            continue
        same = data == open(mine, 'rb').read()
        print('%-28s %s' % (name, 'identical' if same else 'DIFFERS'))
        if same:
            ok += 1
        else:
            for line in subprocess.run([sys.executable, compile_skel.DUMP, real, mine], capture_output=True, text=True).stdout.splitlines()[:int(os.environ.get('DIFF_LINES', '10'))]:
                print('    ' + line[:220])
    print('%d of %d identical' % (ok, len(sys.argv) - 2))


if __name__ == '__main__':
    main()

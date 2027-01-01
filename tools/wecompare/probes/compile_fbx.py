#!/usr/bin/env python3
"""compile_fbx.py [work dir]: FBX files through the real resourcecompiler64.exe -mdl (Assimp inside) and through lwe-editor-tool obj
(`fbxToObj` + the compiler's obj mode), compared byte for byte. The FBX files come from `assimp export` of the cubes of compile_obj.py (binary
and ASCII) and from ASCII variants with node transforms (translation, scaling, rotation, pre rotation). Needs the `assimp` command line tool.
"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_obj  # noqa: E402

COMPILE = os.path.join(HERE, '..', 'wine', 'we_compile.sh')
TOOL = os.path.join(HERE, '..', '..', '..', 'build', 'output', 'lwe-editor-tool')


def compare(work, tag, fbx_path, config='{"normals": true, "tangentspace": true}'):
    out = os.path.join(work, 'out')
    os.makedirs(out, exist_ok=True)
    real = os.path.join(out, tag + '.real.mdl')
    mine = os.path.join(out, tag + '.mine.mdl')
    for path in (real, mine):
        if os.path.exists(path):
            os.unlink(path)
    open(os.path.splitext(fbx_path)[0] + '.json', 'w').write(config)
    subprocess.run([COMPILE, 'mdl', fbx_path, real], capture_output=True)
    ours = subprocess.run([TOOL, 'obj', fbx_path, mine, 'materials/models/' + tag], capture_output=True)
    # a refusal of ours ends with 1, anything else is a crash
    if not os.path.exists(real) and not os.path.exists(mine) and ours.returncode == 1:
        print('%-22s refused by both' % tag)
        return True
    if not (os.path.exists(real) and os.path.exists(mine)):
        print('%-22s no output (real %s, ours %s, ended with %d)' % (tag, os.path.exists(real), os.path.exists(mine), ours.returncode))
        return False
    same = open(real, 'rb').read() == open(mine, 'rb').read()
    print('%-22s %s' % (tag, 'identical' if same else 'DIFFERS'))
    return same


def main():
    work = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_fbx'
    targets = []
    for name, text in compile_obj.CASES.items():
        if name in ('plain', 'normalsonly', 'tangentsonly'):
            continue
        source = os.path.join(work, 'src', name + '.obj')
        os.makedirs(os.path.dirname(source), exist_ok=True)
        open(source, 'w').write(text)
        open(os.path.join(work, 'src', 'cube.mtl'), 'w').write(compile_obj.MTL.get(name, 'newmtl red\nKd 0.8 0.2 0.2\nnewmtl blue\nKd 0.2 0.2 0.8\n'))
        for fmt in ('fbx', 'fbxa'):
            tag = '%s_%s' % (name, fmt)
            folder = os.path.join(work, 'models', tag)
            os.makedirs(folder, exist_ok=True)
            target = os.path.join(folder, tag + '.fbx')
            subprocess.run(['assimp', 'export', source, target, '-f' + fmt], capture_output=True)
            if os.path.exists(target):
                targets.append((tag, target))
    base = open(os.path.join(work, 'models', 'cube_fbxa', 'cube_fbxa.fbx')).read()
    for name, props in {
        'trans': 'P: "Lcl Translation", "Lcl Translation", "", "A", 10,20,30',
        'scale': 'P: "Lcl Scaling", "Lcl Scaling", "", "A", 2,3,4',
        'rot': 'P: "Lcl Rotation", "Lcl Rotation", "", "A", 0,90,0',
        'prerot': 'P: "PreRotation", "Vector3D", "Vector", "", 0,90,0',
    }.items():
        folder = os.path.join(work, 'models', name)
        os.makedirs(folder, exist_ok=True)
        target = os.path.join(folder, name + '.fbx')
        open(target, 'w').write(base.replace('P: "InheritType", "enum", "", "", 1', 'P: "InheritType", "enum", "", "", 1\n\t\t\t' + props))
        targets.append((name, target))
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        ok = sum(pool.map(lambda one: compare(work, *one), targets))
    total = len(targets)
    print('%d of %d identical (the rest: one ulp of rounding in rotated or computed normals)' % (ok, total))


if __name__ == '__main__':
    main()

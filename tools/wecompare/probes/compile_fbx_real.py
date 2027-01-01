#!/usr/bin/env python3
"""compile_fbx_real.py [work dir] [fbx file...]: FBX files made by real modelling tools (the ones the Wallpaper Engine install ships in
projects/defaultprojects/*/models) through the real resourcecompiler64.exe -mdl and through lwe-editor-tool obj, compared byte for byte
(compile_fbx.compare), with the settings the editor's Import Model writes (normals and tangentspace). Without files it takes every .fbx of the
install (LWE_WE_DIR, default the Steam library of this sandbox). WE_INSTALL picks the compiler, see we_compile.sh.
"""
import glob
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_fbx  # noqa: E402

INSTALL = os.environ.get('LWE_WE_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine')


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_fbx_real')
    files = sys.argv[2:] or sorted(glob.glob(os.path.join(INSTALL, 'projects', 'defaultprojects', '*', 'models', '*', '*.fbx')))
    same = 0
    for path in files:
        tag = os.path.basename(os.path.dirname(os.path.dirname(os.path.dirname(path)))) + '_' + os.path.splitext(os.path.basename(path))[0]
        folder = os.path.join(work, 'models', tag)
        os.makedirs(folder, exist_ok=True)
        target = os.path.join(folder, tag + '.fbx')
        shutil.copy(path, target)
        same += compile_fbx.compare(work, tag, target)
    print('%d of %d identical' % (same, len(files)))


if __name__ == '__main__':
    main()

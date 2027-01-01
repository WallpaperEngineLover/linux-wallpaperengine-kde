#!/usr/bin/env python3
"""Copies the shader files of every Workshop item into one folder per item, so the shader dump test can mount them.

Usage:
    shader_corpus.py <workshop content dir> <out dir>

Loose `shaders/` folders and the `shaders/` entries of scene.pkg / gifscene.pkg are copied to <out>/<item id>/shaders.
Items without shader files get no folder. The dump test is `LWE_SHADER_OUT=<dir> LWE_ASSETS_DIR=<assets>
LWE_SHADER_CORPUS=<out dir> tests "[.shaderdump]"`.
"""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from unpack_pkg import extract  # noqa: E402


def collect(item, dest):
    loose = os.path.join(item, 'shaders')

    if os.path.isdir(loose):
        shutil.copytree(loose, os.path.join(dest, 'shaders'), dirs_exist_ok=True)

    for package in ('scene.pkg', 'gifscene.pkg'):
        path = os.path.join(item, package)

        if os.path.isfile(path):
            try:
                extract(path, dest, ['shaders/'])
            except Exception as error:
                print(f'{path}: {error}', file=sys.stderr)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(1)

    root, out = sys.argv[1:]
    count = 0

    if os.path.realpath(root) == os.path.realpath(out):
        sys.exit('the out dir must not be the workshop content dir')

    for name in sorted(os.listdir(root)):
        item = os.path.join(root, name)

        if not os.path.isdir(item):
            continue

        dest = os.path.join(out, name)
        known = os.path.isdir(dest)
        collect(item, dest)

        if os.path.isdir(dest) and not os.path.isdir(os.path.join(dest, 'shaders')):
            if not known:
                shutil.rmtree(dest)
        elif os.path.isdir(dest):
            count += 1

    print(f'{count} items with shaders in {out}')


if __name__ == '__main__':
    main()

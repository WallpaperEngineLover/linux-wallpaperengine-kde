#!/usr/bin/env python3
"""A writable copy of workshop items for live WE: every file is a symlink except the `shaders` folder, which is left out.

    mirror_items.py <out dir> <item id>...      then LWE_WORKSHOP_DIR=<out dir> render_we.py <ids>

WE writes the shaders it compiles (`shaders/blobsSM40/*.dxs`) into the item's folder and uses what it finds there
next time. Blobs left by a Wine whose shader compiler is wrong (system Wine 11.20 draws no shadow bars for 3509578940,
Windows, WineHQ 11.0 and GE-Proton do) would give every later capture the same wrong picture, and the workshop folder
of the sandbox is read-only anyway.
"""
import os
import shutil
import sys

SOURCE = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960')


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out = sys.argv[1]
    if os.path.realpath(out) == os.path.realpath(SOURCE):
        sys.exit('the out dir must not be the workshop content dir')
    for item in sys.argv[2:]:
        source = os.path.join(SOURCE, item)
        target = os.path.join(out, item)
        # a path would lead out of the out dir, to the item itself
        if item in ('', '.', '..') or os.path.basename(item) != item or not os.path.isdir(source):
            sys.exit('%s is not an item id in %s' % (item, SOURCE))
        shutil.rmtree(target, ignore_errors=True)
        os.makedirs(target)
        for name in os.listdir(source):
            if name != 'shaders':
                os.symlink(os.path.join(source, name), os.path.join(target, name))


if __name__ == '__main__':
    main()

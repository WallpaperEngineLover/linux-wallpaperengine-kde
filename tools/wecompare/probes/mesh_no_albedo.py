#!/usr/bin/env python3
"""A 3D mesh whose material loads but has no texture in slot 0 (the unbound g_Texture0 rule). The whole item 2828779339 is
unpacked (its own 3D scene draws the mesh), only the materials of `models/N square` are rewritten.

    mesh_no_albedo.py make <outdir> <variant>

Variants (item 2828779339's `N square.mdl`, three materials, `generic2` shader):
  base      the materials as shipped (control)
  empty     every material has `"textures": []`
  omitted   every material has no `textures` key
  nulltex   `"textures": [null]` (a slot without a name)
Render with render_we.py and render_ours.sh; the pictures show whether both engines draw the missing texture checker, a
white / black mesh or nothing.
"""
import json, os, shutil, subprocess, sys

PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2828779339/scene.pkg'
VARIANTS = ('base', 'empty', 'omitted', 'nulltex')


def make(out, variant):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out], check=True, stdout=subprocess.DEVNULL)
    shutil.copy(os.path.dirname(PKG) + '/project.json', out + '/project.json')
    folder = out + '/materials/models/N square'
    for name in os.listdir(folder):
        if not name.endswith('.json'):
            continue
        path = folder + '/' + name
        material = json.load(open(path))
        for entry in material['passes']:
            if variant == 'empty':
                entry['textures'] = []
            elif variant == 'omitted':
                entry.pop('textures', None)
            elif variant == 'nulltex':
                entry['textures'] = [None]
        json.dump(material, open(path, 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make' and sys.argv[3] in VARIANTS:
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

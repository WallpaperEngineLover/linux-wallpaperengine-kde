#!/usr/bin/env python3
"""WE 2.9's "Transform composition" of a model (options file `separatedtrs`, v26 tail flag 2): a three bone strip whose
middle bone is scaled 2 x 0.5 and whose last bone is turned 45 degrees, held by a clip, compiled by the real
resourcecompiler64. Affine composition shears the last part, separated TRS keeps it a turned rectangle; the white
model on the dark background shows which one the engine draws.

    separated_trs.py make <outdir> on|off
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel as cs  # noqa: E402


def compile_model(out, separated):
    anims = {'hold': {'b1': {'S': [(0, 2, 0.5, 1), (1, 2, 0.5, 1)]}, 'b2': {'R': [(0, 0, 0, 45), (1, 0, 0, 45)]}}}
    scene = cs.strip_scene(cs.chain(3), anims, fps=6)
    cs.compile_scene(out, 'st', scene, {"normals": True, "tangentspace": True, "skinning": True, "separatedtrs": separated})


def make(out, case):
    os.makedirs(out + '/materials/models/st', exist_ok=True)
    compile_model(out, case == 'on')
    json.dump({"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "generic4", "textures": ["util/white", None]}]},
              open(out + '/materials/models/st/mat.json', 'w'))
    json.dump({"file": "scene.json", "type": "scene", "title": "separated trs " + case, "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    layer = {"additive": False, "animation": 1, "blend": 1.0, "blendin": False, "blendout": False, "blendtime": 0.5,
             "id": 81, "name": "hold", "rate": 1.0, "visible": True}
    objects = [{"id": 1, "name": "img", "image": "models/util/solidlayer.json", "size": "1920 1080", "origin": "960 540 0",
                "color": "0.05 0.05 0.08", "alpha": 1.0, "visible": True},
               {"id": 80, "name": "mdl", "model": "models/st.mdl", "origin": "1650 650 0", "scale": "80 80 80",
                "angles": "0 0 0", "locktransforms": False, "parallaxDepth": "0 0", "perspective": False,
                "visible": True, "animationlayers": [layer]}]
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False, "ambientcolor": "1 1 1", "skylightcolor": "1 1 1"},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

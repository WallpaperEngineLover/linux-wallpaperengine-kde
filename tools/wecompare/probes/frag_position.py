#!/usr/bin/env python3
"""A fragment shader that reads gl_Position (the translator's name for the pixel shader's SV_POSITION input, wallpaper64 sub_1400F52E0):
where do its x and y count from, and in what units? The effect paints red where gl_Position.y < 120 and green where gl_Position.x < 160
on a full canvas layer.

    frag_position.py make <outdir>
    frag_position.py read <png>      prints the bounding boxes of the red and the green pixels

Compare live WE on Windows (winvm/scene_shot.sh) with this engine at the same window size (RENDER_SIZE=1284x781 render_ours.sh): a red
band along the top and a green band along the left in both means y counts from the top, as in Direct3D.

Result 2026-11-19 (Windows VM, live WE 2.8.42, window 1284x781): red band over rows 0..119 and green over columns 0..159 in window pixels, a yellow
corner where both hold; this engine gives the same picture (gl_Position is read as gl_FragCoord).
"""
import json
import os
import sys

import numpy as np
from PIL import Image

FRAG = """varying vec2 v_TexCoord;
uniform sampler2D g_Texture0;

void main() {
	vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
	float top = step(gl_Position.y, 120.0);
	float left = step(gl_Position.x, 160.0);
	gl_FragColor = vec4(top, left, 0.25, albedo.a);
}
"""
VERT = """uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;

void main() {
	gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
	v_TexCoord = a_TexCoord;
}
"""


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if isinstance(data, str):
        open(path, 'w').write(data)
    else:
        json.dump(data, open(path, 'w'), indent=1)


def make(out):
    write(out + '/project.json', {"file": "scene.json", "type": "scene", "title": "frag position", "general": {"properties": {}}})
    write(out + '/models/block.json', {"material": "materials/block.json", "autosize": False})
    write(out + '/materials/block.json', {"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                                                       "depthwrite": "disabled", "shader": "genericimage2", "textures": ["util/white"]}]})
    write(out + '/effects/probe_pos/effect.json', {"name": "probe pos", "version": 1, "passes": [{"material": "materials/effects/probe_pos.json"}],
                                                   "dependencies": ["materials/effects/probe_pos.json", "shaders/effects/probe_pos.frag",
                                                                    "shaders/effects/probe_pos.vert"]})
    write(out + '/materials/effects/probe_pos.json', {"passes": [{"blending": "normal", "cullmode": "nocull", "depthtest": "disabled",
                                                                   "depthwrite": "disabled", "shader": "effects/probe_pos"}]})
    write(out + '/shaders/effects/probe_pos.frag', FRAG)
    write(out + '/shaders/effects/probe_pos.vert', VERT)
    layer = {"id": 1, "name": "block", "image": "models/block.json", "origin": "960 540 0", "size": "1920 1080", "visible": True,
             "effects": [{"file": "effects/probe_pos/effect.json", "id": 2, "name": "p", "visible": True, "passes": [{"id": 3}]}]}
    write(out + '/scene.json', {"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                                "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                                            "cameraparallax": False}, "objects": [layer]})


def read(path):
    img = np.asarray(Image.open(path).convert('RGB')).astype(int)
    for name, channel, other in (('red (y < 120)', 0, 1), ('green (x < 160)', 1, 0)):
        mask = (img[..., channel] > 200) & (img[..., other] < 80)
        if not mask.any():
            print('%-18s none' % name)
            continue
        rows, cols = np.where(mask)
        print('%-18s rows %d..%d cols %d..%d of %dx%d' % (name, rows.min(), rows.max(), cols.min(), cols.max(), img.shape[1], img.shape[0]))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 3 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        sys.exit(__doc__)

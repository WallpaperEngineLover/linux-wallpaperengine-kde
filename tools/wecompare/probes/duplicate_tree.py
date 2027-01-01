#!/usr/bin/env python3
"""duplicateLayer on a parent with a child and a grandchild: the copies must keep the hierarchy, so moving, turning and scaling the
copied root carries all of them. Left the original, right the copy (moved, turned by 30 degrees, scaled by 1.5), below a layer
created by createLayer with the copy as its parent.

    duplicate_tree.py make <outdir>
"""
import json
import os
import sys


def make(out):
    os.makedirs(out + '/materials', exist_ok=True)
    os.makedirs(out + '/models', exist_ok=True)
    json.dump({"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericimage2", "textures": ["util/white"]}]}, open(out + '/materials/white.json', 'w'))
    json.dump({"material": "materials/white.json", "width": 100, "height": 100}, open(out + '/models/white.json', 'w'))

    def square(ident, name, origin, color, parent=None, scale="1 1 1"):
        result = {"id": ident, "name": name, "image": "models/white.json", "origin": origin, "scale": scale, "angles": "0 0 0",
                  "size": "100 100", "color": color, "visible": True}
        return result | ({"parent": parent} if parent else {})

    script = """'use strict';
export function init(value) {
  const copy = thisScene.duplicateLayer('root');
  copy.origin = new Vec3(1300, 800, 0);
  copy.angles = new Vec3(0, 0, 30);
  copy.scale = new Vec3(1.5, 1.5, 1);
  const made = thisScene.createLayer({ image: 'models/white.json', parent: copy.id, origin: '0 -150 0', color: '1 1 0' });
  if (made) made.name = 'made';
  return value;
}"""
    json.dump({"file": "scene.json", "type": "scene", "title": "duplicate tree", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"version": 5, "camera": {"center": "0 0 0", "eye": "0 0 1", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0.05 0.05 0.05", "bloom": False,
                           "camerafade": False},
               "objects": [square(1, "root", "400 800 0", "1 0.1 0.1"), square(2, "child", "150 0 0", "0.1 1 0.1", 1, "0.7 0.7 1"),
                           square(3, "grandchild", "0 120 0", "0.2 0.3 1", 2),
                           square(4, "runner", "100 100 0", "1 1 1") | {"alpha": {"script": script, "value": 1.0}}]},
              open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if sys.argv[1:2] != ['make']:
        sys.exit(__doc__)
    make(sys.argv[2])

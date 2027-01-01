#!/usr/bin/env python3
"""WE 2.9 Quick Effects built by hand: WE's template `assets/scenes/qfx` with a synthetic picture, depth map and water
mask in place of what its ONNX generators make, and one entry of `assets/quickeffects/quickeffects.json` applied the way
the entry describes it (base layer effects with their textures, or a post-processing layer with its effects, the
effect's folder copied into the project). How WE's UI assembles a project is not read (wallpaperui.dll); both engines
get the same project, so this compares rendering, not the assembly.

    quick_effects.py make <outdir> <case>     cases: heathaze depthshimmer waterripple depthparallax underwater
                                              cloudmotion reactivefog lightshafts snow rain snowfalling rainfalling
                                              screendrops dustmotes sparkle
    quick_effects.py read <we frame> <ours png>

Animated cases differ by time between the two pictures; `read` prints the mean difference of the whole frame and of
the still top band (the sky, which no case touches except underwater).
The UI copies an effect's files into the project (its `dependencies`), the probe copies the effect's folder; the
shared `waterripplenormal.png` is written as an uncompressed .tex (WE's UI compiles it).
Weather and fog get the script the UI writes (wallpaperui 2.9.50 `sub_1801B4D60` and the fog one before it): the
controllers of the stock module `quickeffects` with baked samples (u, v 0..65535, depth 0..255) and triangles, here a
grid over the picture's ground. The falling particle files are the colliding ones without the operators marked "qfx".
Particles are random: look at the pictures, `read` only tells the overall brightness.
"""
import json
import os
import shutil
import struct
import sys

import numpy as np
from PIL import Image

ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
W, H = 1024, 512
GRID = 12


def tex_bytes(pixels):
    h, w = pixels.shape[:2]
    data = pixels.astype(np.uint8).tobytes()
    out = b'TEXV0005\0TEXI0001\0'
    out += struct.pack('<7i', 0, 2, w, h, w, h, 0)
    out += b'TEXB0002\0' + struct.pack('<ii', 1, 1) + struct.pack('<iiiii', w, h, 0, len(data), len(data)) + data
    return out


def picture():
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    rgb = np.zeros((H, W, 3), np.float32)
    sky = y < H * 0.4
    rgb[sky] = np.stack([60 + 80 * y / H, 120 + 100 * y / H, 230 + 0 * y], -1)[sky]
    ground = ~sky
    checker = ((x // 32 + y // 32) % 2).astype(np.float32)
    rgb[ground] = np.stack([70 + 90 * checker, 140 - 40 * checker, 60 + 30 * checker], -1)[ground]
    sun = (x - 780) ** 2 + (y - 90) ** 2 < 45 ** 2
    rgb[sun] = (255, 230, 120)
    pixels = np.concatenate([rgb, np.full((H, W, 1), 255, np.float32)], -1)
    return np.clip(pixels, 0, 255)


def grey(values):
    v = np.clip(values, 0, 255)
    return np.stack([v, v, v, np.full_like(v, 255)], -1)


def depth():
    y = np.mgrid[0:H, 0:W][0].astype(np.float32)
    return grey(np.where(y < H * 0.4, 0, (y - H * 0.4) / (H * 0.6) * 255))


def clouds():
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    puffs = 0.5 + 0.5 * np.sin(x / W * 2 * np.pi * 6) * np.cos(y / H * np.pi * 8)
    rgb = np.stack([80 + 170 * puffs, 130 + 120 * puffs, 220 + 35 * puffs, np.full_like(puffs, 255)], -1)
    return np.clip(rgb, 0, 255)


def water_mask():
    y = np.mgrid[0:H, 0:W][0].astype(np.float32)
    return grey(np.where(y > H * 0.65, 255, 0))


def copy_effect_folder(out, effect_file):
    folder = os.path.dirname(effect_file)
    source = os.path.join(ASSETS, folder)
    for entry in os.listdir(source):
        path = os.path.join(source, entry)
        if entry == 'effect.json':
            os.makedirs(os.path.join(out, folder), exist_ok=True)
            shutil.copy(path, os.path.join(out, folder, 'effect.json'))
        elif entry in ('materials', 'shaders'):
            shutil.copytree(path, os.path.join(out, entry), dirs_exist_ok=True)


def tree(out, folder):
    for name in ('materials', 'models', 'particles', 'shaders'):
        path = os.path.join(ASSETS, folder, name)
        if os.path.isdir(path):
            shutil.copytree(path, os.path.join(out, name), dirs_exist_ok=True)


def ground_mesh():
    samples, triangles = [], []
    for row in range(GRID + 1):
        for column in range(GRID + 1):
            samples += [round(column / GRID * 65535), round((0.4 + 0.6 * row / GRID) * 65535), round(1 + 254 * row / GRID)]
    for row in range(GRID):
        for column in range(GRID):
            a = row * (GRID + 1) + column
            b, c, d = a + 1, a + GRID + 1, a + GRID + 2
            triangles += [a, c, b, b, c, d]
    return samples, triangles


def put(target, path, value):
    path = path.replace('effect.', 'effects[0].', 1) if path.startswith('effect.') else path
    keys = path.replace('[', '.').replace(']', '').split('.')
    for key in keys[:-1]:
        target = target[int(key)] if key.isdigit() else target.setdefault(key, {})
    target[int(keys[-1]) if keys[-1].isdigit() else keys[-1]] = value


def add_preset(out, scene, entry, collides):
    name = entry['id']
    folder = entry['preset']['path']
    tree(out, folder)
    preset = json.load(open(os.path.join(ASSETS, folder, 'preset.json')))
    target = dict(preset['variants'][entry['preset']['variant']]['objects'][0])
    target.update({"id": 31, "origin": f"{W / 2} {H / 2} 0", "visible": True})
    parent = None
    if any(path.startswith('parent.') for path in entry.get('overrides', {})):
        parent = {"id": 30, "name": name + " parent", "origin": f"{W / 2} {H / 2} 0", "scale": "1 1 1", "angles": "0 0 0",
                  "visible": True, "qfxparent": name}
        target.update({"parent": 30, "origin": "0 0 0"})
    owners = {"object": target, "parent": parent}
    for effect in target.get('effects', []):
        copy_effect_folder(out, effect['file'])
    for path, value in entry.get('overrides', {}).items():
        owner, rest = path.split('.', 1)
        put(owners[owner], rest, value)
    for transform in entry.get('transforms', []):
        if transform['mode'] == 'aspectx':
            continue
        scale = transform['referencescale'] * max(W, H) / transform['referencesize']
        for path in transform['paths']:
            owner, rest = path.split('.', 1)
            before = [float(v) for v in str(owners[owner].get(rest, '1 1 1')).split()]
            factors = (scale, scale, 1 if transform['mode'].endswith('xy') else scale)
            put(owners[owner], rest, ' '.join('%.5f' % (v * f) for v, f in zip(before, factors)))
    for prop in entry.get('properties', []):
        if prop.get('bind'):
            owner, rest = prop['bind'].split('.', 1)
            put(owners[owner], rest, {"user": prop['key'], "value": prop['definition']['value']})
    if name in ('snow', 'rain'):
        colliding = 'particles/quickeffects/' + {'snow': 'snowperspective', 'rain': 'rainperspectiveimpacts'}[name] + '.json'
        system = json.load(open(os.path.join(out, colliding)))
        system['operator'] = [op for op in system['operator'] if op.get('qfx') != 'weatherdepth' or op['name'] == 'movement']
        system['children'] = None
        os.makedirs(os.path.dirname(os.path.join(out, target['particle'])), exist_ok=True)
        json.dump(system, open(os.path.join(out, target['particle']), 'w'))
        target.update({"qfx": name, "qfxcollisionindex": 0})
        samples, triangles = ground_mesh()
        script = ("import { createWeatherController } from 'quickeffects';\n\nconst meshId = 4000;\nconst weatherParticles = {\n"
                  f"{name}: {{ falling: '{target['particle']}', colliding: engine.registerAsset('{colliding}') }},\n}};\n"
                  "const firstDepthSample = 1;\nconst depthMaterial = engine.registerAsset('materials/quickeffects/weatherdepth.json', true);\n"
                  f"const samples = {samples};\nconst triangles = {triangles};\n"
                  "export const { init, applyUserProperties, resizeScreen, destroy } = createWeatherController({\n"
                  "\tsamples, triangles, meshId, firstDepthSample, weatherParticles, depthMaterial\n});\n")
        scene['objects'].append({"id": 29, "name": "Weather depth", "origin": "0 0 0", "scale": "1 1 1", "angles": "0 0 0",
                                 "visible": {"script": script, "value": True}})
        for prop in entry['properties']:
            if prop['key'] == name + 'imagecollisions':
                prop['definition']['value'] = collides
    scene['objects'] += [o for o in (parent, target) if o]


def add_fog(out, scene, entry):
    tree(out, 'quickeffects/reactivefog')
    copy_effect_folder(out, 'effects/fluidsimulation/effect.json')
    open(out + '/materials/quickeffects/fog_relief.tex', 'wb').write(tex_bytes(grey(np.full((64, 64), 128.0))))
    simulation = json.load(open(os.path.join(ASSETS, entry['groundmesh']['source'])))
    simulation.update({"id": 40, "origin": f"{W / 2} {H / 2} 0", "size": f"{W} {W}", "scale": "1 1 1", "angles": "0 0 0"})
    simulation['effects'][0]['id'] = 41
    material = out + '/' + entry['groundmesh']['material']
    ground = json.load(open(material))
    ground['passes'][0]['textures'][0] = '_rt_imageLayerComposite_40_a'
    json.dump(ground, open(material, 'w'))
    samples, triangles = ground_mesh()
    script = ("import { createFogController } from 'quickeffects';\n\nconst simulationLayerId = '40';\n"
              f"const groundMaterial = engine.registerAsset('{entry['groundmesh']['material']}', true);\n"
              f"const samples = {samples};\nconst triangles = {triangles};\nconst sliverFaces = [];\n"
              f"const edgeDistances = {[30] * (len(samples) // 3)};\n"
              "export const { init, applyUserProperties, resizeScreen, destroy } = createFogController({\n"
              "\tsamples, triangles, sliverFaces, edgeDistances, simulationLayerId, groundMaterial\n});\n")
    layer = json.load(open(os.path.join(ASSETS, entry['layer']['file'])))
    layer.update({"id": 42, "scale": "1 1 1", "angles": "0 0 0", "dependencies": [40], "visible": {"script": script, "value": True}})
    scene['objects'] += [simulation, layer]


def make(out, case):
    collides = not case.endswith('falling')
    case = case.replace('falling', '')
    entry = next(e for e in json.load(open(os.path.join(ASSETS, 'quickeffects/quickeffects.json')))['effects'] if e['id'] == case)
    template = os.path.join(ASSETS, 'scenes/qfx')
    shutil.copytree(template, out, dirs_exist_ok=True)
    textures = os.path.join(out, 'materials/quickeffects')
    os.makedirs(textures, exist_ok=True)
    open(textures + '/background.tex', 'wb').write(tex_bytes(picture()))
    open(textures + '/background_depth.tex', 'wb').write(tex_bytes(depth()))
    open(textures + '/water_mask.tex', 'wb').write(tex_bytes(water_mask()))
    shared = os.path.join(ASSETS, 'quickeffects/shared')
    shutil.copytree(shared, out, dirs_exist_ok=True)
    normal = np.asarray(Image.open(textures + '/waterripplenormal.png').convert('RGBA'), np.float32)
    open(textures + '/waterripplenormal.tex', 'wb').write(tex_bytes(normal))

    scene = json.load(open(os.path.join(out, 'scene.json')))
    scene['general']['orthogonalprojection'] = {"width": W, "height": H}
    base = scene['objects'][0]
    base.update({"id": 1, "name": "background", "origin": f"{W / 2} {H / 2} 0", "size": f"{W} {H}", "visible": True})
    scene['general'].update(entry.get('general', {}))
    for effect in entry.get('baselayer', {}).get('effects', []) + entry.get('layer', {}).get('effects', []):
        copy_effect_folder(out, effect['file'])
    if 'baselayer' in entry:
        layer = dict(entry['baselayer'])
        effects = layer.pop('effects', [])
        base.update(layer)
        base['effects'] = [dict(effect, id=10 + index) for index, effect in enumerate(effects)]
    if 'preset' in entry:
        add_preset(out, scene, entry, collides)
    elif case == 'reactivefog':
        add_fog(out, scene, entry)
    elif 'layer' in entry:
        layer = json.load(open(os.path.join(ASSETS, entry['layer']['file'])))
        layer.update({"id": 2, "origin": f"{W / 2} {H / 2} 0", "size": f"{W} {H}", "visible": True,
                      "effects": [dict(effect, id=20 + index) for index, effect in enumerate(entry['layer'].get('effects', []))]})
        if case == 'cloudmotion':
            tree(out, 'quickeffects/cloudmotion')
            copy_effect_folder(out, 'effects/scroll/effect.json')
            os.makedirs(out + '/materials/effects', exist_ok=True)
            shutil.copy(os.path.join(ASSETS, 'effects/waterripple/preview/materials/effects/waterripplenormal.tex'),
                        out + '/materials/effects/waterripplenormal.tex')
            open(textures + '/skytexture.tex', 'wb').write(tex_bytes(clouds()))
            open(textures + '/skymask.tex', 'wb').write(tex_bytes(grey(255 - (depth()[..., 0] > 0) * 255.0)))
            layer['visible'] = False
            base['effects'][0]['passes'][0]['textures'][1] = '_rt_imageLayerComposite_2_a'
            base['dependencies'] = [2]
            for prop in entry['properties']:
                put(layer, prop['bind'].split('.', 1)[1], {"user": prop['key'], "value": prop['definition']['value']})
        scene['objects'].append(layer)
    json.dump(scene, open(os.path.join(out, 'scene.json'), 'w'), indent=1)
    project = json.load(open(os.path.join(out, 'project.json')))
    project['title'] = 'qfx ' + case
    for prop in entry.get('properties', []):
        project['general']['properties'][prop['key']] = prop['definition']
    json.dump(project, open(os.path.join(out, 'project.json'), 'w'), indent=1)


def read(we, ours):
    a = np.asarray(Image.open(we).convert('RGB').crop((4, 30, 1924, 1088)), np.float32)
    b = np.asarray(Image.open(ours).convert('RGB').resize((1920, 1058)), np.float32)
    h = 1058
    diff = np.abs(a - b).mean(-1)
    top = slice(0, int(h * 0.3))
    print(f'mean WE {a.mean():.2f} ours {b.mean():.2f}')
    print(f'whole {diff.mean():.2f}  sky band {diff[top].mean():.2f}  ground {diff[int(h * 0.45):].mean():.2f}')


if __name__ == '__main__':
    if sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    else:
        read(sys.argv[2], sys.argv[3])

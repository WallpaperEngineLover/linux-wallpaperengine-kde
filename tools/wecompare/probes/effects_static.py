#!/usr/bin/env python3
"""Stock effects with non default constants over Knight's background, one tile per effect, in live WE and in this engine.

    effects_static.py make <outdir> [effect names...]   tiles of the time independent effects (or the names given)
    effects_static.py list
    effects_static.py read <we frame> <ours png> <outdir>

The effects' materials and shaders are copied into the scene like workshop scenes ship them (`ES_NO_COPY=1` leaves them out: live
WE then draws the multi pass effects blur, blurprecise, localcontrast and godrays as invisible layers). A `--spec name:@COMBO=value,@OTHER=1` entry sets pass combos (constants stay a third of the way in). Other switches: `ES_HIDE=<tile
indices>`, `ES_NOBG=1`, `ES_PASSTEX='{"blur": {"3": [null, "util/white", null]}}'` (a list sets a pass's textures, a dict is merged into the
pass), `ES_PASS_BASE`, `ES_PASS_STEP`, `ES_EFFECT_BASE`, `ES_OBJECT_BASE` (ids). The layers are `autosize` pictures, their `size` is ignored.

The constants come from the effect's shaders: every `// {"material": ..., "default": ..., "range": [lo, hi]}` uniform gets a
value a third of the way from its default to the end of its range (vectors scale the default), which a default-only check
(the library) never exercises: a particle's refract amount was ignored that way. The tiles are laid out in `layout.json`.
"""
import glob
import json
import os
import re
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
PKG = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960') + '/2515150033/scene.pkg'
STATIC = ['blend', 'blendgradient', 'blur', 'blurprecise', 'blurradial', 'chromaticaberration', 'colorkey', 'edgedetection', 'fisheye',
          'localcontrast', 'opacity', 'perspective', 'skew', 'tint', 'transform', 'twirl', 'iris', 'godrays', 'lightshafts']
COLS = 5
JITTER = '--jitter' in sys.argv
PASS_BASE = int(os.environ.get('ES_PASS_BASE', 700))
PASS_STEP = int(os.environ.get('ES_PASS_STEP', 10))
EFFECT_BASE = int(os.environ.get('ES_EFFECT_BASE', 500))
OBJECT_BASE = int(os.environ.get('ES_OBJECT_BASE', 100))
PASS_TEXTURES = json.loads(os.environ.get('ES_PASSTEX', '{}'))
HIDE = {int(x) for x in os.environ.get('ES_HIDE', '').split(',') if x}


def loose(path):
    text = open(path, errors='replace').read()
    return json.loads(re.sub(r',\s*([\]}])', r'\1', text))


def shader_files(effect_dir, shader):
    found = []
    for base in (ASSETS + '/shaders', effect_dir + '/shaders'):
        for ext in ('frag', 'vert'):
            found += glob.glob('%s/**/%s.%s' % (base, shader, ext), recursive=True)
    return found


def constants_for(effect_dir, material_path):
    candidates = [effect_dir + '/' + material_path, ASSETS + '/' + material_path]
    material = loose(next(c for c in candidates if os.path.exists(c)))
    shader = material['passes'][0]['shader']
    values = {}
    for path in shader_files(effect_dir, shader):
        for match in re.finditer(r'uniform\s+(float|vec2|vec3|vec4)\s+\w+\s*;\s*//\s*(\{.*\})', open(path, errors='replace').read()):
            kind, comment = match.group(1), match.group(2)
            try:
                meta = json.loads(comment)
            except ValueError:
                continue
            key = meta.get('material')
            default = meta.get('default')
            if not key or default is None or meta.get('type') == 'color' or meta.get('hidden'):
                continue
            rng = meta.get('range')
            if 'speed' in key.lower():
                values[key] = 0.0
                continue
            try:
                if kind == 'float':
                    default = float(default)
                    top = rng[1] if rng and rng[1] != default else default * 1.5 + 0.2
                    values[key] = round(default + (top - default) / 3.0, 4)
                else:
                    parts = [float(x) for x in str(default).split()]
                    values[key] = ' '.join('%g' % (p * 1.3 + 0.05 if p else 0.1) for p in parts)
            except (ValueError, TypeError, IndexError):
                continue
    return values


def effect_entry(out, name, spec, defaults, index, k, visible):
    effect_dir = ASSETS + '/effects/' + name
    effect = loose(effect_dir + '/effect.json')
    if not os.environ.get('ES_NO_COPY'):
        # workshop scenes ship their effects' materials and shaders; live WE draws the multi pass ones (blur, localcontrast,
        # godrays: pass targets and binds) as an invisible layer when they are only in the assets folder
        for part in ('materials', 'shaders'):
            if os.path.isdir(effect_dir + '/' + part):
                shutil.copytree(effect_dir + '/' + part, out + '/' + part, dirs_exist_ok=True)
        # the assets hold textures as source images, scenes ship them compiled (live WE cannot load the png): same as the editor does
        tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../build/output/lwe-editor-tool')
        for dirpath, _, files in os.walk(out + '/materials'):
            for file in files:
                base, extension = os.path.splitext(file)
                options = os.path.join(dirpath, base + '.tex-json')
                if extension in ('.png', '.jpg') and os.path.exists(options) and not os.path.exists(os.path.join(dirpath, base + '.tex')) and os.path.exists(tool):
                    subprocess.run([tool, 'tex', os.path.join(dirpath, file), os.path.join(dirpath, base + '.tex'), options],
                                   check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.makedirs(out + '/effects/' + name, exist_ok=True)
        shutil.copy(effect_dir + '/effect.json', out + '/effects/' + name + '/effect.json')
    passes = []
    for pass_index, p in enumerate(effect['passes']):
        if 'material' not in p:
            passes.append({"id": PASS_BASE + index * PASS_STEP + k * 1000 + len(passes)})
            continue
        combo_spec = bool(spec) and '@' in spec
        values = {} if defaults or (spec and not combo_spec) else constants_for(effect_dir, p['material'])
        combos = {}
        if spec:
            for item in spec.split(','):
                key, value = item.split('=', 1)
                if key.startswith('@'):
                    combos[key[1:]] = int(value)
                else:
                    values[key] = float(value) if re.fullmatch(r'-?[\d.]+', value) else value.replace('_', ' ')
        entry = {"constantshadervalues": values, "id": PASS_BASE + index * PASS_STEP + k * 1000 + len(passes)}
        if combos:
            entry["combos"] = combos
        textures = PASS_TEXTURES.get(name, {}).get(str(pass_index))
        if isinstance(textures, dict):
            entry.update(textures)
        elif textures is not None:
            entry["textures"] = textures
        passes.append(entry)
    return {"file": "effects/%s/effect.json" % name, "id": EFFECT_BASE + index + k * 1000, "name": name, "visible": visible, "passes": passes}, passes


def make(out, names, defaults=False, specs=None):
    here = os.path.dirname(os.path.abspath(__file__))
    subprocess.run([sys.executable, here + '/../../unpack_pkg.py', PKG, out, 'centurion 1080p.json', 'centurion 1080p_bg'], check=True,
                   stdout=subprocess.DEVNULL)
    json.dump({"file": "scene.json", "type": "scene", "title": "effects static", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    objects = [{"id": 13, "name": "bg", "image": "models/centurion 1080p.json", "origin": "960 540 0", "size": "1920 1080", "visible": not os.environ.get('ES_NOBG')}]
    layout = {}
    tiles = [(n, None) for n in names] + [(spec.split(':')[0], spec.split(':', 1)[1]) for spec in (specs or [])]
    for index, (tile_name, spec) in enumerate(tiles):
        effects = []
        first_passes = None
        for k, part in enumerate(tile_name.split('+')):
            visible = not part.endswith('!')
            name = part.rstrip('!')
            entry_effect, passes = effect_entry(out, name, spec, defaults, index, k, visible)
            effects.append(entry_effect)
            first_passes = first_passes or passes
        x, y = 190 + (index % COLS) * 385, 900 - (index // COLS) * 220
        full = bool(os.environ.get('ES_FULL'))
        if full:
            x, y = 960, 540
        objects.append({"id": OBJECT_BASE + index, "name": "t_" + tile_name, "image": "models/centurion 1080p.json", "origin": "%d %d 0" % (x, y),
                        "scale": "1 1 1" if full else "%.5f %.5f 1" % ((360 - (index if JITTER else 0)) / 1920.0, 200 / 1080.0), "visible": index not in HIDE,
                        "effects": effects})
        layout['%s#%d' % (tile_name, index)] = [x, y, dict(first_passes[0].get('constantshadervalues', {}), **{'@' + k: v for k, v in first_passes[0].get('combos', {}).items()})]
    json.dump(layout, open(out + '/layout.json', 'w'), indent=1)
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(we_path, ours_path, out):
    layout = json.load(open(out + '/layout.json'))
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    kx, ky = 1916 / 1920.0, 1050 / 1080.0
    for name, (x, y, consts) in layout.items():
        x0, x1, y0, y1 = int((x - 175) * kx), int((x + 175) * kx), int((1080 - y - 95) * ky), int((1080 - y + 95) * ky)
        d = np.abs(a[y0:y1, x0:x1] - b[y0:y1, x0:x1])
        print('%-20s mean diff %6.2f  big %.3f  %s' % (name, d.mean(), (d.max(2) > 30).mean(), json.dumps(consts)[:90]))


if __name__ == '__main__':
    if sys.argv[1:2] == ['list']:
        print(' '.join(STATIC))
    elif len(sys.argv) >= 3 and sys.argv[1] == 'make':
        specs = [a for prev, a in zip(sys.argv[2:], sys.argv[3:]) if prev == '--spec']
        names = [a for prev, a in zip(sys.argv[2:], sys.argv[3:]) if not a.startswith('--') and prev != '--spec']
        make(sys.argv[2], names or ([] if specs else STATIC), '--defaults' in sys.argv, specs)
    elif len(sys.argv) >= 5 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        sys.exit(__doc__)

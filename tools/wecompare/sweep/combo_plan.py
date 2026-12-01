#!/usr/bin/env python3
"""Plan of the combo matrix: every `// [COMBO]` the editor shows for an effect, at every value but its default.

    combo_plan.py <out json> [effects...]

Each tile is one effect with one combo value (and the combos it requires), the constants a third of the way in like the
`constants` variant of effects_sweep.sh. Tiles are grouped 20 to a scene (`probes/effects_static.py make --spec`), the plan
lists the scenes as {"name": ..., "specs": ["effect:@COMBO=value,...", ...]}. Blend modes are tried at every value on the `blend`
effect only (the function is shared by every shader through common_blending.h), at a few elsewhere.
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE + '/../probes')
import effects_static as es  # noqa: E402

PER_SCENE = 20
BLEND_ALL = list(range(33))
BLEND_FEW = [0, 1, 2, 9, 12, 30]
SKIP = {'cloudmotion', 'cursorripple', 'fluidsimulation'}


def combos_of(effect_dir, effect):
    found = {}
    for p in effect['passes']:
        if 'material' not in p:
            continue
        candidates = [effect_dir + '/' + p['material'], es.ASSETS + '/' + p['material']]
        path = next((c for c in candidates if os.path.exists(c)), None)
        if not path:
            continue
        shader = es.loose(path)['passes'][0]['shader']
        for source in es.shader_files(effect_dir, shader):
            for match in re.finditer(r'//\s*\[COMBO\]\s*(\{.*\})', open(source, errors='replace').read()):
                try:
                    meta = json.loads(match.group(1))
                except ValueError:
                    continue
                if meta.get('material') and meta.get('combo'):
                    found.setdefault(meta['combo'], meta)
    return found


def values_of(effect, meta):
    default = meta.get('default', 0)
    if meta.get('type') == 'imageblending':
        values = BLEND_ALL if effect == 'blend' else BLEND_FEW
    elif isinstance(meta.get('options'), dict):
        values = sorted(set(meta['options'].values()))
    else:
        values = sorted({0, 1, default})
    return [v for v in values if v != default]


def main():
    out = sys.argv[1]
    names = sys.argv[2:] or sorted(os.listdir(es.ASSETS + '/effects'))
    tiles = []
    for effect in names:
        effect_dir = es.ASSETS + '/effects/' + effect
        if effect in SKIP or not os.path.exists(effect_dir + '/effect.json'):
            continue
        metas = combos_of(effect_dir, es.loose(effect_dir + '/effect.json'))
        for combo, meta in sorted(metas.items()):
            for value in values_of(effect, meta):
                parts = ['@%s=%d' % (combo, value)]
                for need, need_value in (meta.get('require') or {}).items():
                    parts.append('@%s=%d' % (need, need_value))
                tiles.append('%s:%s' % (effect, ','.join(parts)))
    scenes = [{'name': 'combo%02d' % (i // PER_SCENE), 'specs': tiles[i:i + PER_SCENE]} for i in range(0, len(tiles), PER_SCENE)]
    json.dump(scenes, open(out, 'w'), indent=1)
    print('%d tiles, %d scenes' % (len(tiles), len(scenes)))


if __name__ == '__main__':
    main()

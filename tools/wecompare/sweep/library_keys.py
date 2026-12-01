#!/usr/bin/env python3
"""Keys the installed workshop items use that no engine source mentions.

    library_keys.py [--examples]

The other direction of library_usage.py: for every item it reads scene.json (general and object keys), the particle files the scene
reaches (system, emitter, initializer, operator, renderer and control point keys), the effect, material and model files, and project.json
(general keys and property types), collects the JSON keys per context and prints the ones that do not occur as a quoted string anywhere under
src/WallpaperEngine (except Testing and External). A key listed here is either read through a generic path (a key built at run time,
a user property name) or not supported. Names that are user chosen (script property names, user bound property names, object ids)
are skipped by context.
"""
import collections
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import scan  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
SRC = os.path.join(ROOT, 'src', 'WallpaperEngine')


def engine_strings():
    text = []
    for base, dirs, files in os.walk(SRC):
        if '/Testing' in base or '/External' in base:
            continue
        for name in files:
            if name.endswith(('.cpp', '.h', '.js', '.glsl', '.frag', '.vert')):
                with open(os.path.join(base, name), errors='replace') as f:
                    text.append(f.read().lower())
    return '\n'.join(text)


def keys_of(value, out, prefix, skip=()):
    if isinstance(value, dict):
        for key, inner in value.items():
            if key in skip:
                continue
            out[prefix].add(key)
            keys_of(inner, out, prefix, skip)
    elif isinstance(value, list):
        for inner in value:
            keys_of(inner, out, prefix, skip)


def main():
    code = engine_strings()
    seen = collections.defaultdict(lambda: collections.defaultdict(set))
    for item in sorted(os.listdir(scan.W)):
        root = os.path.join(scan.W, item)
        if not os.path.isdir(root) or not os.listdir(root):
            continue
        src = scan.Source(root)
        project = src.json('project.json') or {}
        local = collections.defaultdict(set)
        for key in (project.get('general') or {}):
            local['project.general'].add(key)
        for prop in ((project.get('general') or {}).get('properties') or {}).values():
            if isinstance(prop, dict):
                local['project.property'].update(prop.keys())
                local['project.propertytype'].add(str(prop.get('type')))
        scene = src.json('scene.json') if project.get('type', 'scene') == 'scene' else None
        if scene:
            for key in scene.get('general') or {}:
                local['scene.general'].add(key)
            for key in scene.get('camera') or {}:
                local['scene.camera'].add(key)
            for obj in scene.get('objects') or []:
                if not isinstance(obj, dict):
                    continue
                kind = 'image' if 'image' in obj else 'particle' if 'particle' in obj else 'sound' if 'sound' in obj else \
                    'light' if 'light' in obj else 'text' if 'text' in obj else 'shape' if 'shape' in obj else 'group' if 'group' in obj else 'other'
                local['object.' + kind].update(obj.keys())
                for effect in obj.get('effects') or []:
                    if isinstance(effect, dict):
                        local['object.effect'].update(effect.keys())
                        for pas in effect.get('passes') or []:
                            if isinstance(pas, dict):
                                local['object.effect.pass'].update(pas.keys())
                if isinstance(obj.get('instanceoverride'), dict):
                    local['object.instanceoverride'].update(obj['instanceoverride'].keys())
                if isinstance(obj.get('animationlayers'), list):
                    for layer in obj['animationlayers']:
                        if isinstance(layer, dict):
                            local['object.animationlayer'].update(layer.keys())
        for name in src.names():
            low = name.lower()
            if not low.endswith('.json') or low in ('project.json', 'scene.json'):
                continue
            data = src.json(name)
            if not isinstance(data, dict):
                continue
            if low.startswith('particles/') or '/particles/' in low:
                local['particle'].update(data.keys())
                for section, label in (('emitter', 'particle.emitter'), ('initializer', 'particle.initializer'),
                                       ('operator', 'particle.operator'), ('renderer', 'particle.renderer'),
                                       ('controlpoint', 'particle.controlpoint'), ('children', 'particle.child')):
                    for entry in data.get(section) or []:
                        if isinstance(entry, dict):
                            local[label].update(entry.keys())
            elif low.startswith('materials/') or '/materials/' in low:
                for pas in data.get('passes') or []:
                    if isinstance(pas, dict):
                        local['material.pass'].update(pas.keys())
            elif low.startswith('effects/') or '/effects/' in low:
                local['effect'].update(data.keys())
                for pas in data.get('passes') or []:
                    if isinstance(pas, dict):
                        local['effect.pass'].update(pas.keys())
            elif low.startswith('models/') or '/models/' in low:
                local['model'].update(data.keys())
        for context, names in local.items():
            for key in names:
                seen[context][key].add(item)
    unknown = 0
    for context in sorted(seen):
        rows = []
        for key, items in seen[context].items():
            if ('"%s"' % key.lower()) in code or key.lower() in code and len(key) > 12:
                continue
            rows.append((len(items), key, sorted(items)[:3]))
        if rows:
            print('%s:' % context)
            for count, key, items in sorted(rows, reverse=True):
                print('  %-34s %3d items%s' % (key, count, '  e.g. ' + ' '.join(items) if '--examples' in sys.argv else ''))
                unknown += 1
    print('%d keys without an engine string' % unknown)


if __name__ == '__main__':
    main()

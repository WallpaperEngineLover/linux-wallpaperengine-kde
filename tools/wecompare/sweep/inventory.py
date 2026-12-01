#!/usr/bin/env python3
"""What live WE ships and the engine parses, against what a probe (tools/wecompare/probes, sweep) has ever named.

    inventory.py [--md <file>]

Lists, per kind, the names that no probe mentions: effects, shaders, particle operators / initializers / emitters /
renderers, and the scene.json keys of the object parsers. A name that is not in any probe has only ever been compared
with live WE through whatever library scene happens to use it (or not at all). The sweep scripts in this folder
close that list; run this after adding probes to see what is left.
"""
import argparse
import os
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent.parent
ASSETS = Path(os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets'))
PARSERS = ROOT / 'src/WallpaperEngine/Data/Parsers'


def probe_text():
    text = ''
    for folder in (HERE.parent / 'probes', HERE):
        for path in sorted(folder.glob('*.py')) + sorted(folder.glob('*.sh')):
            if path.name != 'inventory.py':
                text += path.read_text(errors='replace') + '\n'
    return text


def mentioned(name, text):
    return re.search(r'(?<![A-Za-z0-9_])' + re.escape(name) + r'(?![A-Za-z0-9_])', text) is not None


_library = None


def library_text():
    """Every json file (and shader source) inside the installed workshop scene.pkg files, lower cased, one string per item."""
    global _library
    if _library is None:
        sys.path.insert(0, str(ROOT / 'tools'))
        import unpack_pkg
        _library = {}
        for pkg in sorted(Path(os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960')).glob('*/scene.pkg')):
            try:
                chunks = [data.decode('utf8', 'replace').lower()
                          for _, data in unpack_pkg.entries(pkg, ('.json', '.frag', '.vert'))]
                _library[pkg.parent.name] = '\n'.join(chunks)
            except Exception:
                pass
    return _library


def section(title, names, text, lines, library_pattern=None):
    missing = sorted(n for n in names if not mentioned(n, text))
    lines.append('### %s: %d of %d never named by a probe' % (title, len(missing), len(names)))
    lines.append('')
    if not missing:
        lines.append('none')
    elif library_pattern:
        usage = {n: sum(1 for t in library_text().values() if (library_pattern % n) in t) for n in missing}
        lines.append(', '.join('`%s` (%d)' % (n, usage[n]) for n in missing))
        lines.append('')
        lines.append('In brackets: installed library items that use it. **Never used by an item and never probed: %s**' % (
            ', '.join('`%s`' % n for n in missing if usage[n] == 0) or 'none'))
    else:
        lines.append(', '.join('`%s`' % n for n in missing))
    lines.append('')
    return missing


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--md')
    args = parser.parse_args()
    text = probe_text()
    lines = ['## Probe coverage inventory', '']
    effects = {p.name for p in (ASSETS / 'effects').iterdir() if p.is_dir() and not p.name.startswith('_')}
    section('assets/effects', effects, text, lines, '"effects/%s/effect.json"')
    shaders = {p.stem for p in (ASSETS / 'shaders').glob('*.frag')} | {p.stem for p in (ASSETS / 'shaders').glob('*.vert')}
    shaders = {s for s in shaders if not s.startswith('common')}
    section('assets/shaders', shaders, text, lines, '"shader": "%s"')
    object_parser = (PARSERS / 'ObjectParser.cpp').read_text(errors='replace')
    names = set(re.findall(r'name == "([a-z_0-9]+)"', object_parser))
    emitters = {'boxrandom', 'sphererandom', 'layerimage'}
    renderers = {'sprite', 'spritetrail', 'rope', 'ropetrail'}
    section('particle emitters', emitters, text, lines, '"name": "%s"')
    section('particle renderers', renderers, text, lines, '"name": "%s"')
    initializer_block = object_parser[object_parser.index('ObjectParser::parseParticleInitializer'):object_parser.index('ObjectParser::parseParticleOperator')]
    operator_block = object_parser[object_parser.index('ObjectParser::parseParticleOperator'):object_parser.index('ObjectParser::parseParticleRenderer')]
    section('particle initializers', set(re.findall(r'name == "([a-z_0-9]+)"', initializer_block)), text, lines, '"name": "%s"')
    section('particle operators', set(re.findall(r'name == "([a-z_0-9]+)"', operator_block)), text, lines, '"name": "%s"')
    keys = set()
    for file in sorted(PARSERS.glob('*.cpp')):
        keys |= set(re.findall(r'(?:optional|user|require|find|contains)\s*(?:<[^>]*>)?\s*\(\s*(?:it\s*,\s*)?"([a-z][a-z0-9_]{3,})"', file.read_text(errors='replace')))
    section('scene / object / project json keys the parsers read', keys, text, lines, '"%s"')
    out = '\n'.join(lines)
    if args.md:
        Path(args.md).write_text(out + '\n')
    print(out)


if __name__ == '__main__':
    sys.exit(main())

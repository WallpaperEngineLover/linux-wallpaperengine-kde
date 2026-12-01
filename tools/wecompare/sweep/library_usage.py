#!/usr/bin/env python3
"""Which of the names the sweep still misses does any installed workshop item use?

    library_usage.py [--all]      (--all also prints the names that are used, with their item ids)

inventory.py counts library users through one text pattern per kind and missed some (ropetrail, turbulentvelocityrandom); this reads every
json of every installed scene package and loose folder (scan.py's Source) and matches the names of the TODO lists as json keys or as
`"name"` / `"shader"` values. Names are the 28 object / scene keys nobody had used, the particle emitters, initializers, operators and
renderers, and the shaders no probe drew.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import scan  # noqa: E402

KEYS = '''arcamount arcdirection autosort customsortorder fadesize fogheight fogheightcolor fogheightend fogheightenddensity fogheightstart
fogheightstartdensity huenoise localization maxtoemitperperiod octaves outputcontrolpoint0 projectlayer reflected rootmotion saturationnoise
sizereductionamount skin spritesheetrefreshsync supportsaudioprocessing uvscale uvscrolling valuenoise workshopid'''.split()
EMITTERS = ['layerimage']
RENDERERS = ['ropetrail']
INITIALIZERS = '''inheritcontrolpointvelocity inheritinitialvaluefromevent mapsequencearoundcontrolpoint mapsequencebetweencontrolpoints
remapinitialvalue turbulentvelocityrandom'''.split()
OPERATORS = '''boids collisionbounds collisionmodel collisionquad inheritvaluefromevent maintaindistancebetweencontrolpoints'''.split()
SHADERS = '''composelayer passthrough passthroughblend passthroughlinear passthroughsrgb effectcomposebackground downsample_quarter
downsample_quarter_linear downsample_quarter_bloom downsample_eighth_blur_v blur_h_bloom blur_k3 hdr_downsample combine_hdr combine_hdr_editor
combine_video_hdr clippingmaskimage4 compilerbackdrop error shadowcaster shadowcasterfoliage4 shadowcasterfur4 generic genericimage3 minimal
minimalalpha flatpoint wireframe puppettexturechannels occlusiontest volumetricsback volumetricsfront brushinvert brushpreview editorpaintbrush
editorsprite orthogrid'''.split()
CHILD_EVENTS = ['eventfollow', 'eventspawn', 'eventdeath']


def texts(root):
    src = scan.Source(root)
    for name in src.names():
        if not name.lower().endswith('.json'):
            continue
        data = src.read(name, 4_000_000)
        if data:
            yield data.decode('utf-8-sig', errors='replace').lower()


def referenced_particles(root):
    """particle files a scene object reaches: the object's own file and the child systems those name"""
    src = scan.Source(root)
    scene = src.json('scene.json')
    seen, queue = {}, []
    for obj in (scene or {}).get('objects', []):
        if isinstance(obj, dict) and isinstance(obj.get('particle'), str):
            queue.append(obj['particle'])
    if scene is None:
        # an asset pack has no scene: every particle file it ships counts
        queue.extend(name for name in src.names() if name.lower().startswith('particles/') and name.lower().endswith('.json'))
    while queue:
        name = queue.pop()
        if name in seen:
            continue
        data = src.read(name, 4_000_000)
        seen[name] = data.decode('utf-8-sig', errors='replace').lower() if data else ''
        for child in ((scan.parse_json(data) or {}).get('children') or []) if data else []:
            if isinstance(child, dict) and isinstance(child.get('name'), str):
                queue.append(child['name'])
    return seen


def main():
    folder = scan.W
    uses = {}
    for item in sorted(os.listdir(folder), key=lambda i: int(i) if i.isdigit() else 0):
        root = os.path.join(folder, item)
        if not os.path.isdir(root) or not os.listdir(root):
            continue
        for particle in referenced_particles(root).values():
            for kind, names in (('emitter', EMITTERS), ('renderer', RENDERERS), ('initializer', INITIALIZERS), ('operator', OPERATORS),
                                ('child', CHILD_EVENTS)):
                for name in names:
                    if re.search(r'"(name|type)"\s*:\s*"%s"' % name, particle) or ('"%s"' % name in particle and kind == 'child'):
                        uses.setdefault((kind, name), set()).add(item)
        for text in texts(root):
            for key in KEYS:
                if '"%s"' % key in text:
                    uses.setdefault(('key', key), set()).add(item)
            for shader in SHADERS:
                if re.search(r'"shader"\s*:\s*"%s"' % shader, text):
                    uses.setdefault(('shader', shader), set()).add(item)
    groups = (('key', KEYS), ('emitter', EMITTERS), ('renderer', RENDERERS), ('initializer', INITIALIZERS), ('operator', OPERATORS),
              ('child', CHILD_EVENTS), ('shader', SHADERS))
    for kind, names in groups:
        missing = [n for n in names if (kind, n) not in uses]
        used = [(n, len(uses[(kind, n)])) for n in names if (kind, n) in uses]
        print('%-12s missing %2d of %2d: %s' % (kind, len(missing), len(names), ' '.join(missing) or '-'))
        if '--all' in sys.argv or used:
            print('%-12s used: %s' % ('', ', '.join('%s (%d)' % u for u in used) or '-'))
        for name, count in used:
            if count <= 4:
                print('%-12s   %s: %s' % ('', name, ' '.join(sorted(uses[(kind, name)]))))


if __name__ == '__main__':
    main()

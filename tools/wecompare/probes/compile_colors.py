#!/usr/bin/env python3
"""compile_colors.py [work dir]: vertex colours of static models, the real resourcecompiler64.exe (2.9.50) -mdl against
`lwe-editor-tool obj`, byte for byte. Wavefront files with `v x y z r g b` lines (all, some, none, values to clamp and
round, colours that keep two vertices apart, texture coordinates all alike, the WPX alpha line with three number texture coordinates, homogeneous
positions) and FBX files that `assimp export` made of them (binary and ASCII), each with and without "vertexcolors".
"""
import os
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_fbx  # noqa: E402
import compile_obj  # noqa: E402
import skel_fbx  # noqa: E402

ON = '{"normals": true, "tangentspace": true, "vertexcolors": true}'
OFF = '{"normals": true, "tangentspace": true}'
MTL = 'newmtl red\nKd 0.8 0.2 0.2\nnewmtl blue\nKd 0.2 0.2 0.8\n'

PLAIN = [(1, 0, 0), (0, 1, 0), (0, 0, 1), (1, 1, 0), (0, 1, 1), (1, 0, 1), (0.5, 0.25, 0.75), (1, 1, 1)]
ODD = [(0.2, 0.6, 1 / 3), (0.7, 1.5, -0.2), (0.999, 0.1, 0.3), (0.9, 0.45, 0.55), (0.01, 0.02, 0.03),
       (2 / 3, 0.15, 0.85), (0.35, 0.65, 0.95), (0.001, 0.996, 0.004)]


def coloured(text, colours, every=1):
    lines = text.split('\n')
    k = 0
    for i, line in enumerate(lines):
        if line.startswith('v '):
            if k % every == 0:
                lines[i] = line + ' %.9g %.9g %.9g' % colours[k % len(colours)]
            k += 1
    return '\n'.join(lines)


def split_pair(same_uv=False):
    # two quads side by side whose shared edge is written twice with other colours: joined without colours, apart
    # with them. With one texture coordinate for every corner FindInvalidData drops the channel
    uv = ['1', '1', '1', '1', '1', '1', '1', '1'] if same_uv else ['1', '2', '3', '4', '2', '5', '6', '3']
    return '\n'.join([
        'mtllib cube.mtl', 'o pair',
        'v 0 0 0 1 0 0', 'v 1 0 0 1 0 0', 'v 1 1 0 1 0 0', 'v 0 1 0 1 0 0',
        'v 1 0 0 0 0 1', 'v 2 0 0 0 0 1', 'v 2 1 0 0 0 1', 'v 1 1 0 0 0 1',
        'vt 0 0', 'vt 0.5 0', 'vt 0.5 1', 'vt 0 1', 'vt 1 0', 'vt 1 1', 'vn 0 0 1', 'usemtl red',
        'f 1/%s/1 2/%s/1 3/%s/1 4/%s/1' % tuple(uv[:4]), 'f 5/%s/1 6/%s/1 7/%s/1 8/%s/1' % tuple(uv[4:]), ''])


def wpx(alpha_line=True, colours=True):
    text = compile_obj.cube()
    if colours:
        text = coloured(text, PLAIN)
    text = text.replace('vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1', 'vt 0 0 1.25\nvt 1 0 1.5\nvt 1 1 1.75\nvt 0 1 2')
    return ('# WPX_OBJ_VERTEX_ALPHA_UV3_OFFSET1\n' if alpha_line else '') + text


def homogeneous():
    lines = coloured(compile_obj.cube(), PLAIN).split('\n')
    return '\n'.join(l if not l.startswith('v ') or k % 2 else l for k, l in enumerate(lines)).replace(
        'v -1 -1 -1 1 0 0', 'v -2 -2 -2 2')


OBJ_CASES = {
    'plain': coloured(compile_obj.cube(), PLAIN),
    'odd': coloured(compile_obj.cube(), ODD),
    'some': coloured(compile_obj.cube(), PLAIN, every=3),
    'split': split_pair(),
    'sameuv': split_pair(same_uv=True),
    'sameuv_wpx': '# WPX_OBJ_VERTEX_ALPHA_UV3_OFFSET1\n' + split_pair(same_uv=True),
    'twomat': coloured(compile_obj.two_materials(), PLAIN),
    'wpx': wpx(),
    'wpx_nocol': wpx(colours=False),
    'uvw': wpx(alpha_line=False),
    'homog': homogeneous(),
    'none': compile_obj.cube(),
}
FBX_FROM = ('plain', 'odd', 'twomat', 'split', 'sameuv', 'none')


def obj_case(work, name, text, option, config):
    tag = 'obj_%s_%s' % (name, option)
    folder = os.path.join(work, 'models', tag)
    os.makedirs(folder, exist_ok=True)
    source = os.path.join(folder, tag + '.obj')
    open(source, 'w').write(text)
    open(os.path.join(folder, 'cube.mtl'), 'w').write(MTL)
    return compile_fbx.compare(work, tag, source, config)


def fbx_case(work, name, fmt, option, config):
    tag = '%s_%s_%s' % (name, fmt, option)
    folder = os.path.join(work, 'models', tag)
    os.makedirs(folder, exist_ok=True)
    target = os.path.join(folder, tag + '.fbx')
    source = os.path.join(work, 'src', name + '.obj')
    compile_fbx.subprocess.run(['assimp', 'export', source, target, '-f' + fmt], capture_output=True)
    return compile_fbx.compare(work, tag, target, config) if os.path.exists(target) else None


def layered(sets, unset=False):
    # a file without animation whose mesh has several colour layers
    strip = skel_fbx.quad_strip(3, 1.0, 1.0, 1)
    strip.pop('weights', None)
    corners = [i for polygon in strip['polygons'] for i in polygon]
    values = [[(round(p % 2 / (s + 1), 3), 0.5, 0.25, 1.0) if s != 1 else (k / len(corners), 0.0, 0.0, 1.0)
               for k, p in enumerate(corners)] for s in range(sets)]
    colors = [{'values': v, 'index': [-1 if unset and k % 5 == 2 else k for k in range(len(corners))]} for v in values]
    return skel_fbx.build(dict(bones=[], meshes=[dict(name='body', parent=None, colors=colors, **strip)], stacks={}))


LAYERED = {'one_set': (1,), 'two_sets': (2,), 'three_sets': (3,), 'unset': (1, True)}


def layered_case(work, name, arguments, option, config):
    tag = 'layer_%s_%s' % (name, option)
    folder = os.path.join(work, 'models', tag)
    os.makedirs(folder, exist_ok=True)
    target = os.path.join(folder, tag + '.fbx')
    open(target, 'wb').write(layered(*arguments))
    return compile_fbx.compare(work, tag, target, config)


def main():
    work = sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_colors'
    options = (('on', ON), ('off', OFF))
    os.makedirs(os.path.join(work, 'src'), exist_ok=True)
    open(os.path.join(work, 'src', 'cube.mtl'), 'w').write(MTL)
    for name in FBX_FROM:
        open(os.path.join(work, 'src', name + '.obj'), 'w').write(OBJ_CASES[name])
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        jobs = [pool.submit(obj_case, work, name, text, *option) for name, text in OBJ_CASES.items() for option in options]
        jobs += [pool.submit(fbx_case, work, name, fmt, *option) for name in FBX_FROM for fmt in ('fbx', 'fbxa') for option in options]
        jobs += [pool.submit(layered_case, work, name, arguments, *option) for name, arguments in LAYERED.items() for option in options]
        results = [job.result() for job in jobs]
    results = [result for result in results if result is not None]
    print('%d of %d identical' % (sum(results), len(results)))


if __name__ == '__main__':
    main()

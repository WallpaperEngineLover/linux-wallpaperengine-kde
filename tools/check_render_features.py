#!/usr/bin/env python3
"""Headless render checks for what no unit test can reach: GL passes of effects, meshes and shadow casters.

    tools/check_render_features.py [binary] [--keep]

Each check builds a small scene (tools/wecompare/probes, WE's own asset scenes), renders it with <binary> (default build/output/
linux-wallpaperengine, headless GPU, fixed timestep) and compares frames:

  fluidsimulation   the effect's `swap` commands: dye moves with the velocity, so the frame at 4 s differs from the one at 9 s and
                    warm plume pixels exist (without swap the dye stayed a static blob or nothing)
  fur4 shells       fur4 draws INSTANCECOUNT shells: 13 shells differ from 1 shell
  foliage shadow    the shadow of a foliage4 mesh sways (two times differ), the shadow of a fur4 mesh does not
  layerimage        the left band of WE's layerimage preview keeps the colour of transparent source pixels (no near black particles)
  solid zero size   a solid layer with a zero axis in its size, or without one, draws nothing (live WE on Windows), the 200x200 control does

  animated, no sheet  an image layer with an animated texture but no SPRITESHEET combo draws the whole image (live WE), with the combo the first frame

  view vectors        g_ViewRight, g_ViewUp, g_ViewForward and g_EyePosition reach an effect pass of a 2D scene (wallpaper64's uniform table binds them everywhere)

  auto projection    an orthographic scene with `auto` takes its first image layer's size as the canvas, a 150x90 image fills the window

  effect visible script  a script on an effect's own `visible` (set up by another layer's script) switches the effect on, as in live WE

  fog explicit combo  a genericimage4 layer whose material writes `"FOG": 1` itself is fogged by the scene's distance fog like one that takes the shader's default (the layer
                      is almost covered by the fog colour, live WE; it stayed unfogged when only the shader's own default counted)

  blur preview bind  the blur effect's own preview names its previous-frame bind `prev`; a bind that matches no buffer leaves the slot as it was (live WE draws the blurred
                     picture, the scene drew nothing and logged "Tried to resolve and FBO without any luck: prev")

  second renderer    a particle file with a sprite renderer and a spritetrail renderer draws the trails next to the sprites (more lit pixels than the sprite alone)

  model constant anim an animation on a 3D model material's colour constant runs (CMesh::Part): the model is red early and blue late, a static one keeps its colour

It needs WE's assets folder (LWE_ASSETS_DIR) and the installed workshop folder is not used. Prints `render features: PASS` or `FAIL`.
"""
import glob
import json
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
PROBES = ROOT + '/tools/wecompare/probes'
BINARY = next((a for a in sys.argv[1:] if not a.startswith('--')), ROOT + '/build/output/linux-wallpaperengine')
WORK = tempfile.mkdtemp(prefix='lwe-features-')
failures = []


def render(scene, frame, timestep, out, size='1920x1058'):
    """One headless frame; frame N is N * timestep seconds after the load."""
    copy = os.path.join(WORK, 'bin')
    os.makedirs(copy, exist_ok=True)
    runner = os.path.join(copy, 'lwe-check-bin')
    if not os.path.exists(runner):
        shutil.copy(BINARY, runner)
    env = dict(os.environ, LWE_FIXED_TIMESTEP=str(timestep), LWE_HEADLESS_CURSOR='0.49792,0.51796', PULSE_SERVER='unix:/nonexistent-pulse',
               HEADLESS_RENDER_SIZE=size, HEADLESS_RENDER_DELAY=str(frame), HEADLESS_RENDER_TIMEOUT='90',
               LD_LIBRARY_PATH=os.path.dirname(BINARY) + (':' + os.environ['LD_LIBRARY_PATH'] if os.environ.get('LD_LIBRARY_PATH') else ''))
    subprocess.run([ROOT + '/tools/headless_render.sh', runner, out, '--assets-dir', ASSETS, '--fps', '30', '--msaa', 'x2', '--silent', scene],
                   env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
    if not os.path.exists(out):
        raise RuntimeError('no screenshot for %s frame %d' % (scene, frame))
    return np.asarray(Image.open(out).convert('RGB')).astype(float)


def check(name, ok, detail):
    print('%-18s %-4s %s' % (name, 'ok' if ok else 'FAIL', detail))
    if not ok:
        failures.append(name)


def make(script, scene, *args):
    subprocess.run([sys.executable, PROBES + '/' + script, 'make', scene, *args], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def fluid():
    scene = WORK + '/fluid'
    subprocess.run([sys.executable, PROBES + '/effects_static.py', 'make', scene, 'fluidsimulation', '--defaults'], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=dict(os.environ, ES_FULL='1'))
    early = render(scene, 60, 1 / 15, WORK + '/fluid_a.png')
    late = render(scene, 130, 1 / 15, WORK + '/fluid_b.png')
    warm = ((early[..., 0] > 200) & (early[..., 2] < 120)).mean()
    moved = np.abs(early - late).mean()
    check('fluidsimulation', warm > 0.005 and moved > 0.3, 'warm plume pixels %.3f, frame change %.2f' % (warm, moved))


def fur():
    shells = {}
    for count in (13, 1):
        scene = WORK + '/fur%d' % count
        make('generic4_reflection.py', scene, '--shader', 'fur4', '--const', 'metallic=0.0', 'reflectivity=0.0', 'roughness=1.0')
        for path in glob.glob(scene + '/materials/models/carNoWheels/*.json'):
            material = json.load(open(path))
            for item in material['passes']:
                item['combos']['INSTANCECOUNT'] = count
            json.dump(material, open(path, 'w'), indent=1)
        shells[count] = render(scene, 30, 1 / 30, WORK + '/fur%d.png' % count)
    background = shells[1][5, 5]
    car = (np.abs(shells[13] - background).max(2) > 12).mean()
    change = np.abs(shells[13] - shells[1]).mean()
    check('fur4 shells', car > 0.02 and change > 0.15, 'car pixels %.3f, 13 shells against 1 shell %.2f' % (car, change))


def shadow_sway():
    sways = {}
    light = ['--light', 'light=ldirectional', 'angles=0_0.6_0', 'intensity=3', 'radius=50', 'origin=0_0_0', 'castshadow=true']
    for shader, extra in (('foliage4', ['strengthleaves=0.08', 'strengthbase=0.08', 'foliagespeedbase=2.0', 'foliagespeedleaves=2.0',
                                         'foliageheight=1.0']), ('fur4', [])):
        scene = WORK + '/shadow_' + shader
        make('generic4_reflection.py', scene, '--shader', shader, '--const', 'metallic=0.0', 'reflectivity=0.0', 'roughness=1.0', *extra,
             '--lit-bg', '--lightconfig', 'directional=1', 'directionalshadow=1', *light, '--obj', 'castshadow=true')
        first = render(scene, 40, 1 / 30, WORK + '/shadow_%s_a.png' % shader)
        second = render(scene, 95, 1 / 30, WORK + '/shadow_%s_b.png' % shader)
        sways[shader] = np.abs(first[180:480, 1450:1916] - second[180:480, 1450:1916]).mean()
    check('foliage shadow', sways['foliage4'] > 0.5 and sways['foliage4'] > 5 * sways['fur4'] + 0.1,
          'shadow region change over time: foliage4 %.2f, fur4 %.2f' % (sways['foliage4'], sways['fur4']))


def layerimage():
    scene = WORK + '/layerimage'
    shutil.copytree(ASSETS + '/scenes/particleelementpreviews/layerimage', scene)
    image = render(scene, 100, 1 / 30, WORK + '/layerimage.png')
    band = image[0:500, 100:300]
    dark_green = ((band[..., 1] > band[..., 0] + 8) & (band[..., 1] < 100) & (band.max(2) < 105)).sum()
    check('layerimage', dark_green < 150, 'near black green pixels in the left band: %d (about 1400 before the fix)' % dark_green)


def solid_zero_size():
    scene = WORK + '/solid_zero_size'
    make('solid_zero_size.py', scene)
    image = render(scene, 20, 1 / 30, WORK + '/solid_zero_size.png', size='1920x1080')
    cells = {'green': (300, 540), 'blue': (1650, 540), 'yellow': (1500, 180), 'red': (1650, 900)}
    seen = {name: image[1080 - y, x] for name, (x, y) in cells.items()}
    drawn = [name for name in ('green', 'blue', 'yellow') if seen[name].max() > 40]
    check('solid zero size', not drawn and seen['red'][0] > 200,
          'zero size layers drawn: %s, control red %s' % (drawn or 'none', seen['red'].astype(int).tolist()))


def animated_no_sheet():
    drawn = {}
    for label, args in (('plain', ()), ('sheet', ('--combo',))):
        scene = WORK + '/animated_' + label
        make('animated_no_sheet.py', scene, *args)
        image = render(scene, 20, 1 / 30, WORK + '/animated_%s.png' % label, size='1920x1080')
        drawn[label] = image[1080 - 400, 1210], image[1080 - 700, 700]
    right, left = drawn['plain']
    check('animated, no sheet', right[2] > 200 and left[0] > 200,
          'lower right of the layer %s (blue when the whole image is drawn), upper left %s' % (right.astype(int).tolist(), left.astype(int).tolist()))
    sheet_right = drawn['sheet'][0]
    check('animated, sheet', sheet_right[2] < 60, 'with the combo the lower right shows the first frame (no blue): %s' % sheet_right.astype(int).tolist())


def auto_projection():
    scene = WORK + '/animated_auto'
    make('animated_no_sheet.py', scene, '--auto')
    image = render(scene, 20, 1 / 30, WORK + '/animated_auto.png', size='1920x1080')
    left, right = image[540, 150], image[540, 1800]
    check('auto projection', left[0] > 200 and right[2] > 200,
          'whole image over the window: left %s (red), right %s (blue); a 150x90 corner patch leaves them black'
          % (left.astype(int).tolist(), right.astype(int).tolist()))


def view_vectors():
    scene = WORK + '/view_vectors'
    make('view_vectors.py', scene)
    image = render(scene, 10, 1 / 30, WORK + '/view_vectors.png', size='1920x1080')
    centre = image[540, 960]
    check('view vectors', centre[0] > 200 and centre[1] > 200 and centre[2] > 200,
          'camera axes and eye in an effect pass: %s (255 255 255 when bound, 0 0 0 without)' % centre.astype(int).tolist())


def effect_visible_script():
    scene = WORK + '/effect_visible_script'
    make('effect_visible_script.py', scene)
    image = render(scene, 20, 1 / 30, WORK + '/effect_visible_script.png', size='1920x1080')
    check('effect visible script', image.mean() < 10,
          'mean brightness %.1f (about 1 when the effect\'s visible script, set by another layer, switched the opacity 0.01 effect on; about 87 without)'
          % image.mean())


def angle_script_units():
    root = WORK + '/angle_script_units'
    make('angle_script_units.py', root)
    frames = {name: render(root + '/angle_' + name, 20, 1 / 30, WORK + '/angle_%s.png' % name, size='1920x1080') for name in 'ABCE'}
    gap = {name: float(np.abs(frames[name] - frames['A']).mean()) for name in 'BCE'}
    check('rad2deg script', gap['B'] < 2 and gap['E'] < 2 and gap['C'] > 20,
          'script on the transform effect\'s angle, picture against the 1.5708 rad reference: returns 90 %.1f, returns its own value %.1f, '
          'returns 1.5708 %.1f (WE: 0, 0, 73: a script reads and writes degrees on a rad2deg constant)' % (gap['B'], gap['E'], gap['C']))


def fog_explicit_combo():
    scene = WORK + '/fog_scene'
    make('fog_scene.py', scene, 'dist_near')
    image = render(scene, 20, 1 / 15, WORK + '/fog_scene.png')
    red, green, blue = image.mean(axis=(0, 1))
    check('fog explicit combo', red > 170 and green > 190 and blue > 220,
          'mean colour %.0f %.0f %.0f (fog colour 0.8 0.9 1 covers the layers: about 202 226 251; about 116 90 93 without fog)' % (red, green, blue))


def blur_preview_bind():
    scene = WORK + '/blur_preview'
    shutil.copytree(ASSETS + '/effects/blur/preview', scene)
    image = render(scene, 30, 1 / 15, WORK + '/blur_preview.png')
    spread = image.std(axis=(0, 1)).max()
    check('blur preview bind', spread > 20, 'colour spread %.0f (the blurred monitor and its gear: about 84; a plain 0.7 grey without the picture: 0)' % spread)


def particle_scene(out, renderers):
    for d in ('particles', 'materials/particle', 'models'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "particle renderers", "general": {"properties": {}}}, open(out + '/project.json', 'w'))
    json.dump({"passes": [{"blending": "additive", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["particle/halo"]}]}, open(out + '/materials/particle/m.json', 'w'))
    json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": 12, "distancemax": "0 200 0", "distancemin": "0 -200 0", "origin": "-300 0 0"}],
               "initializer": [{"name": "lifetimerandom", "min": 2, "max": 2}, {"name": "sizerandom", "min": 40, "max": 40},
                               {"name": "velocityrandom", "min": "300 0 0", "max": "300 0 0"}],
               "operator": [{"name": "movement", "gravity": "0 0 0", "drag": 0}],
               "renderer": renderers, "material": "materials/particle/m.json", "maxcount": 200}, open(out + '/particles/p.json', 'w'))
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False, "cameraparallax": False},
               "objects": [{"id": 1, "name": "p", "particle": "particles/p.json", "origin": "960 540 0", "scale": "1 1 1", "angles": "0 0 0",
                            "visible": True}]}, open(out + '/scene.json', 'w'), indent=1)


def second_renderer():
    lit = {}
    for label, renderers in (('sprite', [{"name": "sprite"}]),
                             ('sprite + trail', [{"name": "sprite"}, {"name": "spritetrail", "length": 1.0, "maxlength": 20}])):
        scene = WORK + '/renderers_' + label.replace(' ', '').replace('+', '_')
        particle_scene(scene, renderers)
        image = render(scene, 90, 1 / 30, scene + '.png', size='1920x1080')
        lit[label] = int((image.max(2) > 40).sum())
    check('second renderer', lit['sprite + trail'] > 1.25 * lit['sprite'] > 0,
          'lit pixels: sprite %d, sprite + spritetrail %d (the trails add area, the sprites alone do not)' % (lit['sprite'], lit['sprite + trail']))


def model_constant_animation():
    sys.path.insert(0, PROBES)
    from material_constants import animation
    car = {}
    for label, animated in (('animated', True), ('static', False)):
        scene = WORK + '/model_const_' + label
        make('generic4_reflection.py', scene, '--const', 'metallic=0.0', 'reflectivity=0.0', 'roughness=1.0')
        for path in glob.glob(scene + '/materials/models/carNoWheels/*.json'):
            material = json.load(open(path))
            for item in material['passes']:
                item['constantshadervalues']['color'] = ({"value": "1 0 0", "animation": animation([1, 0, 0], [0, 0, 1], 60)} if animated
                                                         else "1 0 0")
            json.dump(material, open(path, 'w'), indent=1)
        frames = []
        for frame in (4, 56):
            image = render(scene, frame, 1 / 30, WORK + '/model_const_%s_%d.png' % (label, frame))
            mask = np.abs(image - image[5, 5]).max(2) > 12
            frames.append((image[mask, 0].mean() - image[mask, 2].mean()) if mask.any() else 0.0)
        car[label] = frames
    check('model constant anim', car['animated'][0] > car['animated'][1] + 15 and abs(car['static'][0] - car['static'][1]) < 5,
          'red minus blue on the model, early / late: animated %.0f / %.0f (red then blue), static %.0f / %.0f' % (*car['animated'], *car['static']))


def main():
    for name, function in (('fluidsimulation', fluid), ('fur4', fur), ('foliage shadow', shadow_sway), ('layerimage', layerimage),
                           ('solid zero size', solid_zero_size), ('animated, no sheet', animated_no_sheet), ('view vectors', view_vectors), ('auto projection', auto_projection),
                           ('effect visible script', effect_visible_script), ('rad2deg script', angle_script_units),
                           ('fog explicit combo', fog_explicit_combo), ('blur preview bind', blur_preview_bind),
                           ('second renderer', second_renderer), ('model constant anim', model_constant_animation)):
        try:
            function()
        except Exception as error:
            check(name, False, 'error: %s' % error)
    if '--keep' not in sys.argv:
        shutil.rmtree(WORK, ignore_errors=True)
    else:
        print('kept', WORK)
    print('render features: %s' % ('FAIL (%s)' % ', '.join(failures) if failures else 'PASS'))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Headless render checks for what no unit test can reach: GL passes of effects, meshes and shadow casters.

    tools/check_render_features.py [binary] [--keep] [--only=<check>]...      JOBS=<n> checks at a time (3)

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

  second renderer    a particle file draws every renderer of its list: trails next to the sprites, a rope trail behind them, nothing with an empty list (live WE,
                     probes/particle_renderers.py)

  script start        every script's init runs before any applyUserProperties, a camera set there stays, settings keep their decimals, a colour setting
                      is a Vec3, `audioprocessing` is there (live WE 2.9.74)

  layer behind        in a 3D scene an image behind a nearer one stays behind it without and with a blend mode and with fog (live WE)

  a2c transparent     a transparent alphatocoverage layer draws nothing on a target without MSAA, with fog too (it was solid black)

  additive group      a compose layer with blend mode 31 and an invisible child leaves the picture as it is (it was added twice)

  user picture        a user's wide picture on an ordinary image layer is cropped to cover it, not squeezed (live WE)

  text filled later   a text that starts empty and gets its value from another layer's script is drawn (live WE)
  created layer       a layer a script creates runs its init () inside createLayer, the script keeps its own thisLayer (a timer it starts then
                      too), the first update () comes in the same frame and applyUserProperties () never does (live WE 2.9.74,
                      probes/api_cases.py createscript)
  animate getter      engine.animate goes on when the getter it reads the start value from starts 64 more animations (it wrote into freed memory:
                      an ASan build of the engine shows it, the plain one may get away with it)
  old camera path     a path entry a script kept is gone with its camera, also when a new camera takes the id (the engine crashed)
  camera from event   a cameraEvent () handler creates cameras while the engine steps the scene's cameras (it went on in freed memory)
  layers from event   an animationEvent () handler creates layers while the engine updates the scene's objects (it crashed)
  duplicate, moved    duplicateLayer goes on when a script of the copy moves an original child to another parent (it stopped with a script error)
  script model phases a script model that starts empty, loses its shapes or changes its material is drawn with transparentsorting too (it stayed
                      away, or was missing for a frame)
  blend in group      subtractive, lighten and darken children of a compose layer without copybackground blend like in one with it (live WE; they
                      were added)
  path ribbon         an image along a path keeps one tint with an effect, its blend mode and its light on the ribbon (live WE: tinted twice, blended
                      with the flat picture, not drawn at all)
  mask is no picture  a user's texture in another slot than the first crops nothing (live WE)
  mirrored sprite     the occlusion test of a sprite runs once a frame, its mirror image has the size of the sprite itself (live WE)
  script canvas       thisScene.getPerspectiveCanvas () has the corners of engine.canvasSize with --expand-canvas too (it had the expanded ones)
  refused ssao        an ssao.frag the driver refuses is tried once, not every frame
  script members      lights, sprites, camera paths, materials and models have WE 2.9's members for scripts, the paths' name and visible can be set,
                      the root motion can not (live WE, api_cases.py members29)
  particle options    the flags of layerpath and mapsequencearoundcontrolpoint, a path in child systems, one movement operator, blend windows,
                      a box emitter's speed, the speed override on a control point's velocity (live WE, particle_options.py)
  copied references   duplicateLayer points the copies at each other, also at a path or a particle's hidden image further down (live WE; they kept
                      the originals')
  layer id again      a layer made with the id of one that was just destroyed, or that goes later, is found by it and takes children (live WE)
  destroyed layers    a destroy () that destroys its own layer again ends nothing, a layer the scene file has does not come back when a new
                      one names it as parent or dependency, and a copy leaves a child out that was destroyed just before (WE 2.9.72 code)
  missing cookie      a spot light a script makes with a cookie file that is not there lights the scene, with and without its volume
  sorted blend modes  the 2.9 blend modes sort with the transparent objects in a 3D scene (live WE; a farther solid layer covered them)
  blended, no depth   and never write depth, whatever the material says (live WE; they cut holes into what is drawn behind them later)
  hidden puppet       a hidden puppet with castshadow casts none (live WE)
  panel defaults      every particle element, light, sprite, text and path deformation looks the same with the editor panels' defaults written out as
                      without those keys, in 2D and in 3D scenes
  particle defaults   what a missing end colour, distance and direction are in 2D and 3D (live WE, particle_defaults.py: emitters of 3D scenes threw
                      their particles 256 units away)
  script lights       a light a script makes, or whose kind it changes, lights models like one in the file, with generic3 too (live WE 2.9.74; a scene
                      without a light of its own stayed dark), and projects its own picture (it was the first one's)
  bent places         images and texts bent along a path lie on it wherever it is, turned or scaled, and their own parent does not move them (live
                      WE 2.9.74, probes/path_place.py; they were drawn as if every path was at 0 0 0)
  puppet, effect      an effect that changes nothing leaves a lit puppet with a virtual shadow depth as it is (it darkened itself)
  copied group        the copy of a compose layer with a child and an effect, and a compose layer that gets its first child from createLayer, draw the child
                      into their buffer (live WE 2.9.74; it was drawn beside the group, without the effect)
  hidden buffer       what a hidden layer keeps for the ones that read it is its picture without its blend mode, the fog or a puppet's mesh (live WE 2.9.74)
  created emitter     a particle layer made by a script emits from a hidden image (live WE 2.9.74; the image never filled its buffer)
  tinted puppet       an unlit puppet with an effect has its opacity and colour once (live WE 2.9.74)
  reflection offset   generic2 shifts what it reflects down along the floor's normal (live WE 2.9.74; it went up)
  one key clip        a clip of a single key, which has no length, still poses the bones (live WE 2.9.74)
  light slots         a hidden directional light leaves a generic3 model its ambient light (WE points the free slot up; the model went black), one that casts a shadow
                      in a scene without a shadow count does not take the place of another, WE 2.9 shadows one of two that cast and lights with both, a light's
                      volume is there from the first frame, also right after a hidden layer that another one reads (it went into that layer's buffer),
                      --enable-object shows a hidden model

The last checks build their models and textures with the lwe-editor-tool next to the binary.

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
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
PROBES = ROOT + '/tools/wecompare/probes'
BINARY = os.path.abspath(next((a for a in sys.argv[1:] if not a.startswith('--')), ROOT + '/build/output/linux-wallpaperengine'))
WORK = tempfile.mkdtemp(prefix='lwe-features-')
failures = []


def render(scene, frame, timestep, out, size='1920x1058', msaa='x2', args=()):
    """One headless frame; frame N is N * timestep seconds after the load."""
    runner = os.path.join(WORK, 'bin', 'lwe-check-bin')
    env = dict(os.environ, LWE_FIXED_TIMESTEP=str(timestep), LWE_HEADLESS_CURSOR='0.49792,0.51796', PULSE_SERVER='unix:/nonexistent-pulse',
               HEADLESS_RENDER_SIZE=size, HEADLESS_RENDER_DELAY=str(frame), HEADLESS_RENDER_TIMEOUT='90',
               LD_LIBRARY_PATH=os.path.dirname(BINARY) + (':' + os.environ['LD_LIBRARY_PATH'] if os.environ.get('LD_LIBRARY_PATH') else ''))
    with open(out + '.log', 'wb') as log:
        subprocess.run([ROOT + '/tools/headless_render.sh', runner, out, '--assets-dir', ASSETS, '--fps', '30', '--msaa', msaa, '--silent', *args, scene],
                       env=env, stdout=log, stderr=log, check=False)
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
    covered = (np.abs(band - image[2, 2]).max(2) > 30).mean()
    check('layerimage', dark_green < 150 and covered > 0.05,
          'near black green pixels in the left band: %d (about 1400 before the fix), particles on %.2f of it' % (dark_green, covered))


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
    check('effect visible script', 0.2 < image.mean() < 10,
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
                             ('sprite + trail', [{"name": "sprite"}, {"name": "spritetrail", "length": 1.0, "maxlength": 20}]),
                             ('ropetrail', [{"name": "ropetrail", "length": 0.5}]), ('sprite + ropetrail', [{"name": "sprite"}, {"name": "ropetrail", "length": 0.5}]),
                             ('none', [])):
        scene = WORK + '/renderers_' + label.replace(' ', '').replace('+', '_')
        particle_scene(scene, renderers)
        image = render(scene, 90, 1 / 30, scene + '.png', size='1920x1080')
        lit[label] = int((image.max(2) > 40).sum())
    check('second renderer', lit['sprite + trail'] > 1.25 * lit['sprite'] > 0 and lit['sprite + ropetrail'] - 1000 > lit['ropetrail'] > 0 and lit['none'] == 0,
          'lit pixels: ' + ', '.join('%s %d' % entry for entry in lit.items()) + ' (every renderer adds its own)')


def model_constant_animation():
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


def write_scene(name, objects, files=None, properties=None, perspective=False, **general):
    """A project folder: files maps a path to json, or to an image that is saved as it is."""
    scene = os.path.join(WORK, name)
    os.makedirs(scene)
    for path, content in (files or {}).items():
        os.makedirs(os.path.dirname(os.path.join(scene, path)), exist_ok=True)
        if isinstance(content, Image.Image):
            content.save(os.path.join(scene, path))
        else:
            json.dump(content, open(os.path.join(scene, path), 'w'))
    # an effect reads its own files from the project, like the editor copies them
    for effect in (e for o in objects for e in o.get("effects", ())):
        for folder in ('materials', 'shaders'):
            shutil.copytree(os.path.join(ASSETS, os.path.dirname(effect["file"]), folder), os.path.join(scene, folder), dirs_exist_ok=True)
    camera = {"center": "0 0 0", "eye": "0 0 10", "up": "0 1 0"} if perspective else {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"}
    base = {"orthogonalprojection": None if perspective else {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
            "camerafade": False, "cameraparallax": False, "fov": 50.0, "nearz": 0.1, "farz": 1000.0}
    json.dump({"version": 5, "camera": camera, "general": dict(base, **general), "objects": objects}, open(scene + '/scene.json', 'w'))
    json.dump({"file": "scene.json", "type": "scene", "title": name,
               "general": {"supportsaudioprocessing": True, "properties": properties or {}}}, open(scene + '/project.json', 'w'))
    return scene


def solid(ident, origin, size, **more):
    return dict({"id": ident, "name": "s%d" % ident, "image": "models/util/solidlayer.json", "origin": origin, "size": size,
                 "color": "1 1 1", "alpha": 1.0, "visible": True}, **more)


def middle(image, reach=20):
    h, w = image.shape[0] // 2, image.shape[1] // 2
    return image[h - reach:h + reach, w - reach:w + reach].reshape(-1, 3).mean(axis=0)


START = """'use strict';
export var scriptProperties = createScriptProperties ().addColor ({ name: 'tone', label: 't', value: new Vec3 (0, 0, 0) }).finish ();
shared.calls = shared.calls || '';
export function init (value) { shared.calls += 'NAMEi'; return value; }
export function applyUserProperties (p) {
    shared.calls += 'NAMEu';
    shared.user = [String (p.tone), String (p.amount), p.audioprocessing, String (scriptProperties.tone)].join ('|');
    if ('NAME' === 'A') thisScene.setCameraTransforms ({ eye: new Vec3 (3, 0, 10), center: new Vec3 (3, 0, 0) });
}
export function update (value) {
    const camera = thisScene.getCameraTransforms ().eye.x;
    return new Vec3 (shared.calls === 'AiBiAuBu' ? 1 : 0, camera === 3 ? 1 : 0,
                     shared.user === '0.42353 0.1 0.2|0.3|true|0.42353 0.1 0.2' ? 1 : 0);
}
"""


def script_start():
    def scripted(name):
        return {"script": START.replace('NAME', name), "value": "0 0 0", "scriptproperties": {"tone": {"user": "tone", "value": "0 0 0"}}}
    scene = write_scene('script_start', [solid(1, "960 540 0", "1920 1080", color=scripted('A')), solid(2, "0 0 0", "2 2", color=scripted('B'))],
                        properties={"tone": {"type": "color", "value": "0.42353 0.1 0.2", "text": "t"},
                                    "amount": {"type": "slider", "value": 0.3, "min": 0, "max": 1, "fraction": True, "text": "a"}})
    order, camera, settings = middle(render(scene, 5, 1 / 30, scene + '.png')) > 200
    check('script start', order and camera and settings, 'call order %s, camera kept %s, settings %s' % tuple(
        'ok' if v else 'wrong' for v in (order, camera, settings)))


def layer_behind():
    material = {"passes": [{"shader": "genericimage4", "blending": "normal", "cullmode": "nocull", "depthtest": "enabled",
                            "depthwrite": "enabled", "textures": ["util/white"]}]}
    files = {"materials/flat.json": material, "models/flat.json": {"material": "materials/flat.json", "width": 100, "height": 100},
             "materials/glass.json": {"passes": [dict(material["passes"][0], blending="translucent")]},
             "models/glass.json": {"material": "materials/glass.json", "width": 100, "height": 100}}
    front = {"id": 1, "name": "front", "image": "models/flat.json", "origin": "0 0 2", "size": "100 100", "scale": "0.03 0.03 1", "color": "1 0 0"}
    fog = {"fogdistance": True, "fogdistancecolor": "0 0 1", "fogdistancestart": 0.0, "fogdistanceend": 1000.0,
           "fogdistancestartdensity": 0.0, "fogdistanceenddensity": 0.1}
    seen = {}
    for label, blend, general in (('plain', 0, {}), ('blend mode', 6, {}), ('fog', 0, fog)):
        back = {"id": 2, "name": "back", "image": "models/glass.json", "origin": "0 0 0", "size": "100 100", "scale": "0.09 0.09 1",
                "color": "0 1 0", "colorBlendMode": blend}
        scene = write_scene('behind_' + label.replace(' ', ''), [front, back], files, perspective=True, **general)
        image = render(scene, 5, 1 / 30, scene + '.png')
        side = image[image.shape[0] // 2, int(image.shape[1] * 0.64)]
        seen[label] = (middle(image), side)
    ok = all(m[0] > 150 and m[1] < 60 and side[1] > 100 for m, side in seen.values())
    check('layer behind', ok, ', '.join('%s: middle %d %d %d, beside it %d %d %d' % (k, *m, *side) for k, (m, side) in seen.items()))


def a2c_transparent():
    files = {"materials/a2c.json": {"passes": [{"shader": "genericimage4", "blending": "alphatocoverage", "cullmode": "nocull",
                                                "depthtest": "enabled", "depthwrite": "enabled", "textures": ["util/white"]}]},
             "models/a2c.json": {"material": "materials/a2c.json", "width": 64, "height": 64}}
    levels = {}
    fog = {"fogdistance": True, "fogdistancecolor": "0 0 0", "fogdistancestart": 0.0, "fogdistanceend": 1000.0,
           "fogdistancestartdensity": 0.0, "fogdistanceenddensity": 0.1}
    for label, general in (('plain', {}), ('fog', fog)):
        back = solid(1, "0 0 0", "100 100", scale="0.2 0.2 1", color="0 0.6 0")
        card = dict({"id": 2, "name": "card", "image": "models/a2c.json", "origin": "0 0 2", "size": "64 64", "scale": "0.05 0.05 1",
                     "alpha": 0.0})
        scene = write_scene('a2c_' + label.replace(' ', ''), [back, card], files, perspective=True, **general)
        levels[label] = middle(render(scene, 5, 1 / 30, scene + '.png', msaa='none'))[1]
    check('a2c transparent', all(v > 100 for v in levels.values()), 'green behind it: %s (solid black: 0)' % ', '.join('%s %d' % kv for kv in levels.items()))


def additive_group():
    group = {"id": 2, "name": "group", "image": "models/util/composelayer.json", "origin": "960 540 0", "size": "800 400",
             "colorBlendMode": 31, "copybackground": False}
    scene = write_scene('additive_group', [solid(1, "960 540 0", "1920 1080", color="0.3 0.3 0.3"), group,
                                           solid(3, "0 0 0", "400 100", parent=2, alpha=0.0)])
    image = render(scene, 5, 1 / 30, scene + '.png')
    check('additive group', image[10, 10, 0] > 40 and abs(middle(image)[0] - image[10, 10, 0]) < 4, 'inside %d, outside %d (added twice: double)' % (middle(image)[0], image[10, 10, 0]))


def user_picture():
    picture = Image.new('RGB', (400, 100), (255, 0, 0))
    picture.paste((0, 255, 0), (150, 0, 250, 100))
    files = {"materials/own.json": {"passes": [{"shader": "genericimage2", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                                                "depthwrite": "disabled", "textures": ["util/white"], "usertextures": ["picture"]}]},
             "models/own.json": {"material": "materials/own.json", "width": 100, "height": 100}, "files/wide.png": picture}
    layer = {"id": 1, "name": "own", "image": "models/own.json", "origin": "960 540 0", "size": "600 600"}
    scene = write_scene('user_picture', [layer], files, {"picture": {"type": "scenetexture", "value": "files/wide.png", "text": "p"}})
    image = render(scene, 10, 1 / 30, scene + '.png')
    row = image[image.shape[0] // 2]
    green, red = int(((row[:, 1] > 150) & (row[:, 0] < 90)).sum()), int(((row[:, 0] > 150) & (row[:, 1] < 90)).sum())
    check('user picture', green > 500 and red < 40, 'green %d, red %d pixels in the middle row (cropped: 600 and 0, squeezed: 150 and 450)' % (green, red))


def text_filled_later():
    fill = "'use strict';\nexport function update (value) { thisScene.getLayer ('late').text = 'HHHHHH'; return value; }"
    text = {"id": 2, "name": "late", "text": "", "font": "systemfont_arial", "pointsize": 64.0, "origin": "960 540 0", "scale": "1 1 1",
            "color": "1 1 1", "size": "900 300", "horizontalalign": "center", "verticalalign": "center", "padding": 8}
    scene = write_scene('text_later', [solid(1, "0 0 0", "2 2", visible={"script": fill, "value": True}), text])
    lit = int((render(scene, 10, 1 / 30, scene + '.png').max(2) > 150).sum())
    check('text filled later', lit > 2000, 'lit pixels %d (never drawn: 0)' % lit)


KEPT_PATH = """'use strict';
let entry, frame = 0;
export function update (value) {
    frame++;
    if (frame === 3) {
        entry = thisScene.getLayer ('cam').getPath (3);
        thisScene.destroyLayer ('cam');
    }
    if (frame === 6) thisScene.createLayer ({ id: 90, name: 'other', camera: 'default', origin: '0 0 0' });
    if (frame < 9) return value;
    entry.rate = 2;
    entry.play ();
    return new Vec3 (0, thisScene.getLayer ('other') && entry.name === undefined && entry.rate === undefined && !entry.visible ? 1 : 0, 0);
}
"""


def old_camera_path():
    paths = [{"name": 'p%d' % i, "id": 'p%d' % i, "visible": True, "options": {"fps": 30.0, "length": 15, "mode": "loop"}} for i in range(4)]
    cam = {"id": 90, "name": "cam", "camera": "default", "origin": "0 0 0", "visible": True, "fov": 50.0, "zoom": 1.0,
           "queuemode": "sequential", "path": "scripts/paths.json"}
    scene = write_scene('old_camera_path', [cam, solid(1, "960 540 0", "1920 1080", color={"script": KEPT_PATH, "value": "1 0 0"})],
                        {"scripts/paths.json": {"paths": paths}})
    red, green, _ = middle(render(scene, 20, 1 / 30, scene + '.png'))
    check('old camera path', green > 200 and red < 60, 'colour %d %d (still the camera\'s: 0 0)' % (red, green))


ANIMATE_GETTER = """'use strict';
let read = 0, value = 0, frame = 0;
const others = Array.from ({ length: 64 }, () => ({ q: 0 }));
const target = {
    get p () {
        if (read++ === 0) for (const other of others) engine.animate (other, 'q', 1, { seconds: 0.1 });
        return value;
    },
    set p (next) { value = next; }
};
export function update () {
    if (++frame === 2) engine.animate (target, 'p', 1, { seconds: 0.2, delay: 0.1 });
    return new Vec3 (0, read > 0 && value === 1 && others.every (other => other.q === 1) ? 1 : 0, 0);
}
"""


def animate_getter():
    scene = write_scene('animate_getter', [solid(1, "960 540 0", "1920 1080", color={"script": ANIMATE_GETTER, "value": "1 0 0"})])
    red, green, _ = middle(render(scene, 30, 1 / 30, scene + '.png'))
    check('animate getter', green > 200 and red < 60, 'colour %d %d (an animation did not end: 0 0)' % (red, green))


CREATED_LAYER = """'use strict';
let frame = 0, good = false, timer = '';
const still = 'export function update (value) { return value; }';
const kid = `shared.log = ['top ' + thisLayer.name];
export function init () { shared.log.push ('init ' + thisLayer.name); }
export function applyUserProperties () { shared.log.push ('user'); }
export function update (value) { if (shared.log.length < 3) shared.log.push ('update ' + (shared.now === engine.runtime)); return value; }`;
export function update () {
    if (++frame === 2) {
        shared.now = engine.runtime;
        const own = thisLayer.name;
        const layer = thisScene.createLayer ({ name: 'kid', image: 'models/util/solidlayer.json', size: '4 4', alpha: { value: 1, script: kid },
                                              visible: { value: true, script: still }, scale: { value: '1 1 1', script: still } });
        engine.setTimeout (() => { timer = thisLayer.name; }, 10);
        good = shared.log.join () === 'top ' + own + ',init kid' && thisLayer.name === own && layer.name === 'kid';
    }
    return new Vec3 (0, good && timer === thisLayer.name && shared.log[2] === 'update true' ? 1 : 0, 0);
}
"""


def created_layer():
    scene = write_scene('created_layer', [solid(1, "960 540 0", "1920 1080", color={"script": CREATED_LAYER, "value": "1 0 0"})])
    red, green, _ = middle(render(scene, 10, 1 / 30, scene + '.png'))
    check('created layer', green > 200 and red < 60, 'colour %d %d (another order: 0 0)' % (red, green))


CAMERA_EVENT = """'use strict';
let events = 0;
export function update (value) { return value; }
export function cameraEvent (event) {
    if (event.type !== 'pathstarted' || ++events !== 2) return;
    for (let i = 0; i < 9; i++) thisScene.createLayer ({ name: 'new' + i, camera: 'default', origin: '0 0 0', visible: false });
    shared.made = thisScene.getLayer ('new8') ? 1 : 0;
}
"""
CAMERAS_MADE = "export function update () { return new Vec3 (0, shared.made === 1 ? 1 : 0, 0); }"


def camera_from_event():
    paths = [{"name": 'p%d' % i, "id": 'p%d' % i, "visible": True, "options": {"fps": 30.0, "length": 5, "mode": "single"}} for i in range(3)]
    cameras = [{"id": 90 + i, "name": 'cam%d' % i, "camera": "default", "origin": "0 0 0", "visible": True, "fov": 50.0, "zoom": 1.0,
                "queuemode": "sequential", "path": "scripts/paths.json"} for i in range(4)]
    cameras[0]["zoom"] = {"value": 1.0, "script": CAMERA_EVENT}
    scene = write_scene('camera_from_event', cameras + [solid(1, "960 540 0", "1920 1080", color={"script": CAMERAS_MADE, "value": "1 0 0"})],
                        {"scripts/paths.json": {"paths": paths}})
    red, green, _ = middle(render(scene, 25, 1 / 30, scene + '.png'))
    check('camera from event', green > 200 and red < 60, 'colour %d %d (no cameras made: 0 0)' % (red, green))


HIDDEN_PATH = """'use strict';
let frame = 0, first = '', gone = '', second = '';
const name = () => String ((thisLayer.getCurrentPath () || {}).name);
export function update (value) {
    frame++;
    if (frame === 5) {
        first = name ();
        thisLayer.getPath (1).visible = false;
        thisLayer.getPath (2).name = 'renamed';
        thisLayer.getCurrentPath ().visible = false;
        gone = name ();
    }
    if (frame === 8) second = name ();
    shared.camera = first === 'p0' && gone === 'undefined' && second === 'renamed' && !thisLayer.playPath (0) && thisLayer.playPath ('renamed');
    return value;
}
"""
MEMBERS = """'use strict';
let frame = 0, good = '';
export function update () {
    if (++frame === 12) {
        const light = thisScene.getLayer ('light'), sprite = thisScene.getLayer ('sprite'), model = thisScene.getLayer ('box');
        const material = thisScene.getLayer ('tinted').getEffect (0).getMaterial (0);
        light.volumetricsscattering = 0.25;
        sprite.rotation = 45;
        good += light.volumetricsscattering === 0.25 && light.distance === 100 && light.penumbra === 7 ? 'l' : '';
        good += sprite.size === 2 && sprite.rotation === 45 && !('rootmotion' in sprite) ? 's' : '';
        good += material.colorwrite === 'enabled' && material.castshadow === true ? 'm' : '';
        material.colorwrite = 'disabled';
        try { model.rootMotionDeltaYaw = 5; } catch (error) { good += error.name === 'TypeError' ? 'r' : ''; }
        good += shared.camera ? 'c' : '';
    }
    return new Vec3 (0, good === 'lsmrc' ? 1 : 0, 0);
}
"""


def script_members():
    paths = [{"name": 'p%d' % i, "id": 'p%d' % i, "visible": True, "options": {"fps": 30.0, "length": 300, "mode": "loop"}} for i in range(3)]
    tint = [{"file": "effects/tint/effect.json", "id": 90, "name": "", "passes": [{"constantshadervalues": {"alpha": 1.0, "color": "1 0 0"}}]}]
    scene = write_scene('script_members', [
        {"id": 2, "name": "light", "light": "lpoint", "origin": "0 0 0", "visible": True,
         "penumbra": {"value": 1.0, "script": "export function update () { return 7; }"}},
        {"id": 3, "name": "sprite", "sprite": "materials/sprite.json", "origin": "0 0 0", "size": 2.0, "visible": False},
        {"id": 4, "name": "cam", "camera": "default", "origin": "0 0 0", "visible": True, "fov": 50.0, "queuemode": "sequential",
         "zoom": {"value": 1.0, "script": HIDDEN_PATH}, "path": "scripts/paths.json"},
        {"id": 5, "name": "box", "model": "models/box.mdl", "origin": "0 -500 0", "visible": True},
        solid(1, "960 540 0", "1920 1080", color={"script": MEMBERS, "value": "1 0 0"}),
        solid(6, "960 540 0", "400 400", name="tinted", effects=tint)],
        {"scripts/paths.json": {"paths": paths}, "materials/sprite.json": {"passes": [{"shader": "billboard4", "combos": {"SPRITE": 1},
                                                                                       "blending": "additive", "textures": ["util/white"]}]},
         "materials/box/mat.json": {"passes": [{"shader": "generic4", "blending": "normal", "textures": ["util/white"]}]}})
    cube_model(scene, 'box', 'materials/box')
    image = render(scene, 25, 1 / 30, scene + '.png')
    (red, green, _), beside = middle(image), image[529, 1500]
    check('script members', beside[1] > 200 and beside[0] < 60 and green > 200 and red < 60,
          'colour %d %d (a member missing: 0 0), under the layer that writes no colour %d %d' % (beside[0], beside[1], red, green))


def particle_options():
    import particle_options as probe
    from particle_paths import centre, mask
    scene = WORK + '/particle_options'
    make('particle_options.py', scene)
    image = render(scene, 135, 1 / 15, scene + '.png', size='1920x1080') / 255
    seen = {}
    for i, entry in enumerate(probe.CELLS):
        x, y = centre(i)
        left = max(0, x - 192)
        lit = np.flatnonzero(mask(image[max(0, 1080 - y - 180):1080 - y + 180, left:x + 192], entry["color"]).any(axis=0)) + left - x
        spots = int((np.diff(lit) > 1).sum()) + 1 if len(lit) else 0
        seen[entry["label"]] = (spots, int(lit.min()) if len(lit) else 0, int(lit.max()) if len(lit) else 0)
    want = {"path frame velocity": lambda n, low, high: high > 170, "count override": lambda n, low, high: n == 4,
            "count, no flag": lambda n, low, high: n == 8, "sequence per period": lambda n, low, high: 0 < n < 10,
            "child on the path": lambda n, low, high: n == 6, "child restarted": lambda n, low, high: 4 < n < 16,
            "around, count": lambda n, low, high: n == 3, "around, per period": lambda n, low, high: high > 50 and low > -5,
            "movement first": lambda n, low, high: n == 1, "path first": lambda n, low, high: n > 10,
            "turbulence, no blend": lambda n, low, high: n == 1, "angular, no blend": lambda n, low, high: n > 0 and high - low < 44,
            "box speed": lambda n, low, high: low < -100 or high > 100, "box speed override": lambda n, low, high: 60 < max(-low, high) < 90,
            "point velocity": lambda n, low, high: 40 < max(-low, high) < 66}
    wrong = ['%s %s' % (label, seen[label]) for label in want if not want[label](*seen[label])]
    check('particle options', not wrong, '%d of %d as in live WE%s' % (len(want) - len(wrong), len(want), ''.join(', ' + w for w in wrong)))


def tool(*args):
    folder = os.path.dirname(BINARY)
    subprocess.run([folder + '/lwe-editor-tool', *args], env=dict(os.environ, LD_LIBRARY_PATH=folder), check=True, stdout=subprocess.DEVNULL)


LAYERS_FROM_EVENT = """'use strict';
let events = 0;
export function update (value) { return value; }
export function animationEvent () {
    if (++events !== 2) return;
    for (let i = 0; i < 200; i++) thisScene.createLayer ({ name: 'new' + i, image: 'models/util/solidlayer.json', size: '2 2', origin: '0 0 0' });
    shared.made = thisScene.getLayer ('new199') ? 1 : 0;
}
"""


def layers_from_event():
    import compile_skel
    import skel_fbx
    models = [{"id": 80 + i, "name": "rig%d" % i, "model": "models/rig.mdl", "origin": "0 0 0", "visible": True,
               "animationlayers": [{"id": 180 + i, "name": "a", "animation": 1, "additive": False, "blend": 1.0, "rate": 1.0, "visible": True}]} for i in range(8)]
    models[0]["visible"] = {"value": True, "script": LAYERS_FROM_EVENT}
    scene = write_scene('layers_from_event', [solid(1, "960 540 0", "1920 1080", color={"script": CAMERAS_MADE, "value": "1 0 0"})] + models,
                        {"materials/mat.json": {"passes": [{"shader": "generic4", "blending": "normal", "textures": ["util/white"]}]},
                         "models/rig.json": {"skinning": True, "editor": {"events": [{"name": "step", "frame": 3, "clip": 1}]}}})
    strip = compile_skel.strip_scene(compile_skel.chain(3), {'a': {'b1': {'R': compile_skel.spin(2, 40, 3, 0.5)}}})
    with open(scene + '/models/rig.fbx', 'wb') as fbx:
        fbx.write(skel_fbx.build(strip, binary=True))
    tool('skelmdl', scene + '/models/rig.fbx', scene + '/models/rig.mdl', 'materials')
    red, green, _ = middle(render(scene, 40, 1 / 30, scene + '.png'))
    check('layers from event', green > 200 and red < 60, 'colour %d %d (no layers made: 0 0)' % (red, green))


MOVES_CHILD = """'use strict';
if (shared.child && !shared.moved) { shared.moved = true; shared.child.setParent (shared.other); }
export function update (value) { return value; }
"""
DUPLICATES = """'use strict';
let copy, frame = 0;
export function update (value) {
    if (++frame === 3) {
        shared.child = thisScene.getLayer ('child');
        shared.other = thisScene.getLayer ('other');
        copy = thisScene.duplicateLayer ('root');
    }
    return new Vec3 (0, copy && shared.moved && shared.child.getParent ().name === 'other' ? 1 : 0, 0);
}
"""


def duplicate_moved():
    layers = [solid(1, "960 540 0", "1920 1080", color={"script": DUPLICATES, "value": "1 0 0"}),
              dict(solid(2, "0 0 0", "2 2", visible={"script": MOVES_CHILD, "value": True}), name='root'),
              dict(solid(3, "0 0 0", "2 2", parent=2), name='child'), dict(solid(4, "0 0 0", "2 2"), name='other')]
    scene = write_scene('duplicate_moved', layers)
    red, green, _ = middle(render(scene, 10, 1 / 30, scene + '.png'))
    check('duplicate, moved', green > 200 and red < 60, 'colour %d %d (no copy: 0 0)' % (red, green))


SCRIPT_MODEL = """'use strict';
const square = (r, material) => ({ vertexBuffer: new Float32Array (r ? [-r, -r, 0, r, -r, 0, r, r, 0, -r, -r, 0, r, r, 0, -r, r, 0] : []),
                                   vertexFormat: [IModelData.POSITION], material: 'materials/' + material + '.json' });
let model, frame = 0;
export function init (value) {
    model = thisScene.createModelData ({ shapes: [square (FIRST, 'solid')], boundingBoxMins: new Vec3 (-2, -2, -2), boundingBoxMaxs: new Vec3 (2, 2, 2) });
    thisScene.createLayer ({ model, name: 'made', origin: '0 0 0' });
    return value;
}
export function update (value) {
    frame++;
    if (frame === 3 && EMPTIED) engine.setTimeout (() => model.replaceData ({ shapes: [null] }), 0);
    if (frame === 6) engine.setTimeout (() => model.replaceData ({ shapes: [square (2, 'SECOND')] }), 0);
    return value;
}
"""


def script_model_phases():
    flat = {"shader": "flat", "blending": "normal", "cullmode": "nocull", "depthtest": "enabled", "depthwrite": "enabled"}
    files = {"materials/solid.json": {"passes": [flat]}, "materials/glass.json": {"passes": [dict(flat, blending="translucent")]}}
    seen = {}
    for label, first, emptied, second, frame in (('starts empty', '0', 'false', 'solid', 12), ('emptied', '1', 'true', 'solid', 12),
                                                 ('new material', '1', 'false', 'glass', 7)):
        script = SCRIPT_MODEL.replace('FIRST', first).replace('EMPTIED', emptied).replace('SECOND', second)
        scene = write_scene('script_model_' + label.replace(' ', '_'), [{"id": 1, "name": "host", "origin": "0 0 0", "visible": {"script": script, "value": True}}],
                            files, perspective=True, transparentsorting=True)
        seen[label] = middle(render(scene, frame, 1 / 30, scene + '.png'))[0]
    check('script model phases', all(v > 200 for v in seen.values()), ', '.join('%s %d' % kv for kv in seen.items()) + ' (missing: 0)')


def blend_in_group():
    seen = {}
    for mode in ('subtractive', 'lighten', 'darken'):
        files = {"materials/m.json": {"passes": [{"shader": "genericimage4", "blending": mode, "cullmode": "nocull", "depthtest": "disabled",
                                                  "depthwrite": "disabled", "textures": ["util/white"]}]},
                 "models/m.json": {"material": "materials/m.json", "width": 100, "height": 100}}
        for background in (True, False):
            group = {"id": 2, "name": "group", "image": "models/util/composelayer.json", "origin": "960 540 0", "size": "800 400",
                     "copybackground": background}
            child = {"id": 4, "name": "child", "image": "models/m.json", "origin": "0 0 0", "size": "100 100", "scale": "3 3 1", "color": "0.5 0.5 0.5", "parent": 2}
            scene = write_scene('blend_%s_%d' % (mode, background), [group, solid(3, "0 0 0", "800 400", parent=2, color="0.8 0.6 0.4"), child], files)
            seen.setdefault(mode, []).append(middle(render(scene, 5, 1 / 30, scene + '.png')))
    drawn = np.abs(seen['lighten'][0] - (204, 153, 128)).max() < 4 and seen['subtractive'][0].max() < 100
    check('blend in group', drawn and all(np.abs(a - b).max() < 3 for a, b in seen.values()),
          ', '.join('%s %s' % (mode, ' / '.join('%d %d %d' % tuple(c) for c in colours)) for mode, colours in seen.items()) + ' (with / without)')


def path_ribbon():
    material = {"shader": "genericimage4", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                "textures": ["util/white"]}
    files = {"materials/plain.json": {"passes": [material]}, "materials/lit.json": {"passes": [dict(material, combos={"LIGHTING": 1})]}}
    files.update({"models/%s.json" % name: {"material": "materials/%s.json" % name, "width": 400, "height": 200} for name in ('plain', 'lit')})
    path = {"id": 5, "name": "path", "origin": "0 0 0", "visible": True,
            "path": {"closed": False, "points": [{"position": "-300 0 0", "mode": 3}, {"position": "300 0 0", "mode": 3}]}}
    effect = [{"file": "effects/opacity/effect.json", "id": 90, "name": "", "passes": [{"constantshadervalues": {"alpha": 1.0}}]}]
    seen = []
    for label, model, more in (('effect', 'plain', {"color": "0.5 0.5 0.5", "effects": effect}), ('blended', 'plain', {"color": "0.2 0.2 0.2", "colorBlendMode": 31}),
                               ('lit', 'lit', {}), ('lit effect', 'lit', {"effects": effect})):
        image = dict({"id": 6, "name": "ribbon", "image": "models/%s.json" % model, "origin": "960 540 0", "size": "400 200", "color": "1 1 1", "visible": True,
                      "pathdeform": True, "pathdeformsource": 5, "pathdeformmode": 1, "pathdeformprogress": 1.0}, **more)
        scene = write_scene('path_' + label.replace(' ', '_'), [solid(1, "960 540 0", "1920 1080", color="0 0 0.4"), path, image], files, ambientcolor="0.5 0 0", skylightcolor="0.5 0 0")
        json_path = scene + '/scene.json'
        with open(json_path) as file:
            data = json.load(file)
        data["version"] = 3
        with open(json_path, 'w') as file:
            json.dump(data, file)
        # past the end of the flat picture
        seen.append(render(scene, 5, 1 / 30, scene + '.png')[529, 1210])
    effected, blended, lit, lit_effect = seen
    ok = abs(effected[0] - 128) < 4 and abs(blended[0] - 51) < 4 and abs(blended[2] - 153) < 4
    ok = ok and lit[0] > 60 and lit[2] < 20 and np.abs(lit - lit_effect).max() < 4
    check('path ribbon', ok, 'effect %d (tinted twice: 64), blended %d %d (51 153), lit %d %d and with an effect %d %d (not drawn: 0 102)'
          % (effected[0], blended[0], blended[2], lit[0], lit[2], lit_effect[0], lit_effect[2]))


def mask_is_no_picture():
    base = Image.new('RGBA', (400, 100), (255, 0, 0, 255))
    base.paste((0, 255, 0, 255), (0, 0, 40, 100))
    files = {"materials/own.json": {"passes": [{"shader": "genericimage2", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                                                "depthwrite": "disabled", "textures": ["base"], "usertextures": [None, "picture"]}]},
             "models/own.json": {"material": "materials/own.json", "width": 400, "height": 100}, "files/tall.png": Image.new('RGB', (400, 100)),
             "work/base.png": base}
    layer = {"id": 1, "name": "own", "image": "models/own.json", "origin": "960 540 0", "size": "400 400"}
    scene = write_scene('mask_slot', [layer], files, {"picture": {"type": "scenetexture", "value": "files/tall.png", "text": "p"}})
    tool('tex', scene + '/work/base.png', scene + '/materials/base.tex')
    row = render(scene, 10, 1 / 30, scene + '.png')[529]
    green = int(((row[:, 1] > 150) & (row[:, 0] < 90)).sum())
    check('mask is no picture', 30 < green < 50, 'green %d pixels in the middle row (whole: 40, cropped: 0)' % green)


def cube_model(scene, name, material):
    os.makedirs(scene + '/models', exist_ok=True)
    import compile_skel
    import skel_fbx
    with open(scene + '/models/%s.fbx' % name, 'wb') as fbx:
        fbx.write(skel_fbx.build(dict(bones=[], meshes=[compile_skel.box_mesh(name)], stacks={}), binary=True))
    tool('skelmdl', scene + '/models/%s.fbx' % name, scene + '/models/%s.mdl' % name, material, 'noskin')


COPIES = """'use strict';
let frame = 0;
export function update (value) {
    if (++frame === 5) thisScene.duplicateLayer ('root').origin = new Vec3 (0, 500, 0);
    return value;
}
"""


def copied_references():
    system = {"emitter": [{"id": 1, "name": "layerimage", "rate": 3000}], "operator": [], "renderer": [{"name": "sprite"}],
              "initializer": [{"name": "lifetimerandom", "min": 1000, "max": 1000}, {"name": "sizerandom", "min": 14, "max": 14}],
              "material": "materials/dot.json", "maxcount": 3000, "flags": 0, "starttime": 0}
    files = {"particles/image.json": system,
             "materials/dot.json": {"passes": [{"shader": "genericparticle", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                                                "depthwrite": "disabled", "textures": ["particle/halo"]}]}}
    points = [{"position": "200 100 0", "mode": 3}, {"position": "1000 100 0", "mode": 3}]
    layers = [{"id": 1, "name": "host", "origin": "0 0 0", "visible": {"script": COPIES, "value": True}},
              {"id": 10, "name": "root", "origin": "0 0 0", "visible": True},
              solid(11, "0 0 0", "100 100", color="0 1 0", parent=10, pathfollow=True, pathsource=12, pathprogress=0.5),
              {"id": 12, "name": "path", "origin": "0 0 0", "visible": True, "parent": 10, "path": {"closed": False, "points": points}},
              {"id": 13, "name": "dots", "particle": "particles/image.json", "origin": "0 0 0", "visible": True, "parent": 10,
               "dependencies": [{"id": 14, "index": 0, "type": "emitterimage"}]},
              solid(14, "1400 100 0", "150 100", color="1 0 0", parent=10, visible=False)]
    scene = write_scene('copied_references', layers, files)
    image = render(scene, 90, 1 / 30, scene + '.png', size='1920x1080')
    follower, dots = image[460:500, 580:620, 1].mean(), image[450:510, 1350:1450, 0].mean()
    check('copied references', follower > 200 and dots > 90, 'follower %d, dots %d (at the originals: 0 and 0)' % (follower, dots))


SAME_ID = """'use strict';
let layers = [], frame = 0;
const make = id => thisScene.createLayer ({ id, name: 'made' + frame, image: 'models/util/solidlayer.json', size: '10 10', origin: '960 540 0' });
export function update (value) {
    frame++;
    if (frame === 3) layers = [make (77), make (78), make (79)];
    if (frame === 6) { thisScene.destroyLayer (layers[0]); thisScene.destroyLayer (layers[1]); layers[0] = make (77); layers[2] = make (79); }
    if (frame === 7) layers[1] = make (78);
    if (frame === 9) thisScene.destroyLayer (thisScene.getLayerByID ('79'));
    if (frame === 15) {
        const kids = [77, 78, 79].map (parent => thisScene.createLayer ({ name: 'kid', image: 'models/util/solidlayer.json', size: '10 10', parent }));
        shared.found = layers.filter ((layer, i) => thisScene.getLayerByID (String (77 + i)) === layer).length;
        shared.kept = kids.filter ((kid, i) => kid.getParent () === layers[i]).length;
    }
    return new Vec3 ((shared.found || 0) / 3, (shared.kept || 0) / 3, 0);
}
"""


def layer_id_again():
    scene = write_scene('layer_id_again', [solid(1, "960 540 0", "1920 1080", color={"script": SAME_ID, "value": "0 0 0"})])
    image = render(scene, 25, 1 / 30, scene + '.png')
    found, kept = (round(float(v) * 3 / 255) for v in image[200, 200, :2])
    check('layer id again', found == 3 and kept == 3, '%d of 3 found, %d of 3 with children' % (found, kept))


AGAIN = """'use strict';
export function init (value) { shared.inits = (shared.inits || 0) + 1; return value; }
export function update (value) { shared.updates = (shared.updates || 0) + 1; return value; }
export function destroy () { thisScene.destroyLayer (thisLayer); }
"""
DESTROYED = """'use strict';
const AGAIN = SCRIPT;
let frame = 0, made, copy, before, result;
export function update (value) {
    frame++;
    if (frame === 3) made = thisScene.createLayer ({ image: 'models/util/solidlayer.json', size: '10 10', origin: '0 0 0', alpha: { script: AGAIN, value: 1 } });
    if (frame === 5) { thisScene.destroyLayer (thisScene.getLayer ('s5')); thisScene.destroyLayer (made); }
    if (frame === 12) {
        before = [shared.inits, shared.updates];
        made = thisScene.createLayer ({ image: 'models/util/solidlayer.json', size: '10 10', parent: 5 });
        thisScene.destroyLayer (thisScene.getLayer ('s7'));
        copy = thisScene.duplicateLayer (thisScene.getLayer ('s6'));
    }
    if (frame === 30) result = new Vec3 (made ? 1 : 0, before[0] > 0 && before[1] > 0 && shared.inits === before[0] && shared.updates === before[1] ? 1 : 0, copy && copy.getChildren ().length === 1 ? 1 : 0);
    return result || new Vec3 (0, 0, 0);
}
"""


def destroyed_layers():
    small = lambda ident, **more: solid(ident, "100 100 0", "50 50", **more)
    scene = write_scene('destroyed_layers', [solid(1, "960 540 0", "1920 1080", color={"script": DESTROYED.replace('SCRIPT', json.dumps(AGAIN)), "value": "0 0 0"}),
                                             small(5, alpha={"script": AGAIN, "value": 1.0}), small(6, dependencies=[5]), small(7, parent=6), small(8, parent=6)])
    made, gone, copied = render(scene, 45, 1 / 30, scene + '.png')[200, 200]
    check('destroyed layers', min(made, gone, copied) > 200, 'layer made %d, the old one stays gone %d, one child copied %d (no picture: the engine ended)' % (made, gone, copied))


def missing_cookie():
    lamp = {"name": "lamp", "light": "lspot", "origin": "0 6 0", "angles": "0 0 -1.57", "color": "1 0.9 0.8", "intensity": 4.0, "radius": 14.0, "exponent": 1.0,
            "innercone": 40.0, "outercone": 60.0, "visible": True, "usecookie": True, "cookie": "cookie/notthere"}
    files = {"materials/floor/mat.json": {"passes": [{"shader": "generic4", "blending": "normal", "cullmode": "normal", "depthtest": "enabled",
                                                      "depthwrite": "enabled", "combos": {"LIGHTING": 1}, "textures": ["util/white"]}]}}
    means = []
    for name, code in (('none', ''), ('made', json.dumps(lamp)), ('volume', json.dumps(dict(lamp, castvolumetrics=True)))):
        script = SCRIPT_LIGHT.replace('CODE', 'thisScene.createLayer (%s);' % code if code else '')
        scene = write_scene('missing_cookie_' + name, [{"id": 1, "name": "floor", "model": "models/floor.mdl", "origin": "0 -2 0", "scale": "9 0.05 9", "visible": True},
                                                       {"id": 9, "name": "host", "origin": "0 0 0", "visible": {"script": script, "value": True}}], files, perspective=True)
        cube_model(scene, 'floor', 'materials/floor')
        means.append(render(scene, 14, 1 / 30, scene + '.png', size='960x540').mean())
    check('missing cookie', min(means[1:]) > means[0] + 0.5, 'mean brightness %.1f without the light, %.1f, %.1f with its volume (no picture: the engine ended)' % tuple(means))


def blended_images(name, blending, depth, sorting):
    flat = {"shader": "genericimage4", "cullmode": "nocull", "depthtest": depth, "depthwrite": depth, "textures": ["util/white"]}
    files = {"materials/front.json": {"passes": [dict(flat, blending=blending)]}, "materials/back.json": {"passes": [dict(flat, blending="normal")]}}
    for side in ('front', 'back'):
        files["models/%s.json" % side] = {"material": "materials/%s.json" % side, "width": 100, "height": 100}
    layers = [{"id": 1, "name": "front", "image": "models/front.json", "origin": "0 0 1", "size": "2 2", "color": "0.6 0.4 0.2"},
              {"id": 2, "name": "back", "image": "models/back.json", "origin": "0 0 -1", "size": "4 4", "color": "0.2 0.5 0.8"}]
    scene = write_scene(name + '_' + blending, layers, files, perspective=True, transparentsorting=sorting)
    return middle(render(scene, 8, 1 / 30, scene + '.png')).round().astype(int).tolist()


def sorted_blend_modes():
    seen = {m: blended_images('sorted', m, 'disabled', True) for m in ('translucent', 'screen', 'lighten')}
    expected = {'translucent': [153, 102, 51], 'screen': [173, 179, 214], 'lighten': [153, 128, 204]}
    check('sorted blend modes', all(np.abs(np.subtract(seen[m], expected[m])).max() < 4 for m in seen),
          ', '.join('%s %s' % kv for kv in seen.items()) + ' (covered: [51, 128, 204])')


def blended_no_depth():
    seen = {m: blended_images('depth', m, 'enabled', False) for m in ('translucent', 'subtractive', 'multiply')}
    check('blended, no depth', all(np.abs(np.subtract(v, [51, 128, 204])).max() < 4 for v in seen.values()),
          ', '.join('%s %s' % kv for kv in seen.items()) + ' (a hole: [0, 0, 0])')


def hidden_puppet():
    lit = {"shader": "genericimage4", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
           "combos": {"LIGHTING": 1}}
    vertices = [{"id": i, "position": "%d %d 0" % (x - 64, y - 64), "offset": "0 0 0", "uvs": "%g %g" % (x / 128, 1 - y / 128),
                 "indices": "0 0 0 0", "weights": "1 0 0 0"} for i, (x, y) in enumerate([(0, 0), (128, 0), (0, 128), (128, 128)])]
    puppet = {"texture": "materials/puppet", "material": "puppet", "vertices": vertices, "faces": [[0, 1, 2], [1, 3, 2]], "facepriorities": [0, 0],
              "bones": [{"name": "root", "origin": "0 0 0", "angles": "0 0 0", "parent": -1, "priority": 0, "id": 0}]}
    files = {"materials/wall.json": {"passes": [dict(lit, textures=["util/white"])]}, "materials/puppet.json": {"passes": [dict(lit, textures=["puppet"])]},
             "materials/puppet.png": Image.new('RGBA', (128, 128), (255, 0, 0, 255)),
             "models/wall.json": {"material": "materials/wall.json", "width": 1920, "height": 1080},
             "models/puppet.json": {"version": "PUED0003", "skinning": True, "puppet": puppet},
             "models/layer.json": {"material": "materials/puppet.json", "puppet": "models/puppet.mdl", "width": 128, "height": 128}}
    light = {"id": 3, "name": "light", "light": "ldirectional", "origin": "900 500 400", "angles": "30 20 0", "radius": 2000.0, "intensity": 2.0,
             "color": "1 1 1", "visible": True, "castshadow": True, "cascadedistance0": 1500.0, "cascadedistance1": 3000.0, "cascadedistance2": 6000.0}
    seen = {}
    for label, more in (('visible', {}), ('hidden', {"visible": False})):
        layers = [{"id": 1, "name": "wall", "image": "models/wall.json", "origin": "960 540 0", "size": "1920 1080"},
                  dict({"id": 2, "name": "puppet", "image": "models/layer.json", "origin": "960 540 150", "scale": "4 4 4", "size": "128 128", "alpha": 0.6,
                        "visible": True, "castshadow": True}, **more), light]
        scene = write_scene('puppet_' + label, layers, files, ambientcolor="0.1 0.1 0.1", skylightcolor="0.1 0.1 0.1",
                            lightconfig={"directional": 1, "directionalshadow": 1})
        tool('tex', scene + '/materials/puppet.png', scene + '/materials/puppet.tex')
        tool('mdl', scene + '/models/puppet.json', scene + '/models/puppet.mdl')
        image = render(scene, 20, 1 / 30, scene + '.png', args=('--shadows', 'high'))
        seen[label] = int((image[..., 2] < image[529, 100, 2] * 0.7).sum())
    check('hidden puppet', seen['hidden'] < 100 and seen['visible'] > 10000, 'dark pixels: hidden %d, visible %d' % (seen['hidden'], seen['visible']))


def mirrored_sprite():
    files = {"materials/floor/mat.json": {"passes": [{"shader": "generic2", "blending": "normal", "cullmode": "nocull", "depthtest": "enabled", "depthwrite": "enabled",
                                                      "combos": {"REFLECTION": 1}, "constantshadervalues": {"Color": "0 0 0"}, "textures": ["util/white"]}]},
             "materials/spot.json": {"passes": [{"shader": "billboard4", "blending": "translucent", "cullmode": "nocull", "depthtest": "enabled",
                                                 "depthwrite": "disabled", "combos": {"SPRITE": 1, "LIGHTING": 0}, "textures": ["util/white"]}]}}
    floor = {"id": 2, "name": "floor", "model": "models/floor.mdl", "origin": "0 -1 0", "scale": "9 0.01 9", "visible": True}
    sprite = {"id": 3, "name": "sprite", "sprite": "materials/spot.json", "origin": "0 1.5 0", "scale": "1 1 1", "visible": True}
    scene = write_scene('mirrored_sprite', [floor, sprite], files, perspective=True)
    cube_model(scene, 'floor', 'materials/floor')
    image = render(scene, 20, 1 / 30, scene + '.png', msaa='x4')
    lit = image[:, image.shape[1] // 2, 0] > 5
    half = image.shape[0] // 2
    itself, mirrored = int(lit[:half].sum()), int(lit[half:].sum())
    check('mirrored sprite', itself > 10 and abs(itself - mirrored) < 0.15 * itself, '%d rows, mirrored %d (tested for every view: mirrored twice as high)' % (itself, mirrored))


CANVAS = """'use strict';
export function update () {
    const canvas = thisScene.getPerspectiveCanvas (), size = engine.canvasSize;
    const same = (a, b) => Math.abs (a - b) < 0.5 ? 1 : 0;
    return new Vec3 (0, same (canvas.bottomRight.x, size.x) * same (canvas.topLeft.y, size.y) * same (size.x, 1920), 0);
}
"""


def script_canvas():
    scene = write_scene('script_canvas', [solid(1, "960 540 0", "1920 1080", color={"script": CANVAS, "value": "1 0 0"}), solid(2, "2200 540 0", "800 400")])
    red, green, _ = middle(render(scene, 5, 1 / 30, scene + '.png', args=('--expand-canvas',)))
    check('script canvas', green > 200 and red < 60, 'colour %d %d (other corners: 0 0)' % (red, green))


def refused_ssao():
    scene = write_scene('refused_ssao', [{"id": 2, "name": "box", "model": "models/box.mdl", "origin": "0 0 0", "visible": True}],
                        {"materials/box/mat.json": {"passes": [{"shader": "generic4", "blending": "normal", "combos": {"LIGHTING": 1}, "textures": ["util/white"]}]}},
                        perspective=True, ambientcolor="1 1 1", skylightcolor="1 1 1")
    cube_model(scene, 'box', 'materials/box')
    os.makedirs(scene + '/shaders')
    with open(scene + '/shaders/ssao.frag', 'w') as shader:
        shader.write('float CalculateAmbientVisibility () { return broken; }\nvoid main () { gl_FragColor = vec4 (0.0); }\n')
    lit = middle(render(scene, 20, 1 / 30, scene + '.png', args=('--ssao', 'ultra')))[0]
    with open(scene + '.png.log', errors='replace') as log:
        tries = log.read().count('SSAO shader failed to compile')
    check('refused ssao', 0 < tries < 5 and lit > 200, 'compiled %d times in 20 frames, brightness %d' % (tries, lit))


def panel_defaults():
    folder = os.path.dirname(BINARY)
    panels = json.loads(subprocess.run([folder + '/lwe-editor-tool', 'panels'], env=dict(os.environ, LD_LIBRARY_PATH=folder), check=True,
                                       capture_output=True).stdout)
    # layerimage and layerpath need a layer to read, an empty colour list is not a missing one
    left_out = ('layerimage', 'layerpath', 'colorlist')
    elements = [(section, name) for section in ('general', 'renderer', 'emitter', 'initializer', 'operator') for name in panels[section] if name not in left_out]
    columns = 9
    seen = []

    def system(section, name, values, unit):
        vector = lambda *at: ' '.join(str(round(v * unit, 6)) for v in at)
        own = dict(values, id=9, name=name)
        data = {"emitter": [{"id": 1, "name": "boxrandom", "rate": 60, "directions": "1 1 0", "distancemin": "0 0 0", "distancemax": vector(50, 30, 0)}],
                "operator": [{"id": 2, "name": "movement"}], "renderer": [{"id": 6, "name": "sprite"}],
                "initializer": [{"id": 3, "name": "lifetimerandom", "min": 2, "max": 2}, {"id": 4, "name": "sizerandom", "min": 8 * unit, "max": 8 * unit},
                                {"id": 5, "name": "velocityrandom", "min": vector(-20, 30, 0), "max": vector(20, 60, 0)}],
                "controlpoint": [{"id": 0, "offset": "0 0 0", "flags": 0}, {"id": 1, "offset": vector(50, 20, 0), "flags": 0}],
                "material": "materials/dot.json", "maxcount": 128}
        if section == 'general':
            data.update(values)
        elif section in ('emitter', 'renderer'):
            data[section] = [own]
        else:
            data[section] = [e for e in data[section] if e["name"] != name] + [own]
        return data

    dot = {"shader": "genericparticle", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled", "textures": ["util/white"]}
    spot = {"shader": "billboard4", "blending": "translucent", "cullmode": "nocull", "depthtest": "enabled", "depthwrite": "disabled",
            "combos": {"SPRITE": 1, "LIGHTING": 0}, "textures": ["util/white"]}
    lit = {"shader": "generic4", "blending": "normal", "cullmode": "normal", "depthtest": "enabled", "depthwrite": "enabled", "combos": {"LIGHTING": 1},
           "textures": ["util/white"]}
    for kind, unit in (('flat', 1), ('deep', 0.0075)):
        images = []
        for written in (False, True):
            files = {"materials/dot.json": {"passes": [dot]}, "materials/spot.json": {"passes": [spot]}, "materials/floor/mat.json": {"passes": [lit]}}
            values = lambda section, name: panels[section][name][kind] if written else {}
            objects = []
            for i, (section, name) in enumerate(elements):
                x, y = 110 + i % columns * 212, 960 - i // columns * 130
                files['particles/p%d.json' % i] = system(section, name, values(section, name), unit)
                objects.append({"id": 10 + i, "name": name, "particle": "particles/p%d.json" % i, "visible": True,
                                "origin": "%d %d 0" % (x, y) if kind == 'flat' else "%.4f %.4f 0" % ((x - 960) * unit, (y - 540) * unit)})
            if kind == 'flat':
                objects += [{"id": 200, "name": "path", "origin": "0 0 0", "path": {"closed": False, "points": [{"position": "-300 0 0", "mode": 3}, {"position": "300 0 0", "mode": 3}]}},
                            dict(values('layer', 'text'), id=201, name="text", text={"value": "Text"}, origin="400 80 0", size="200 80"),
                            dict(values('layer', 'deform'), id=202, name="image", image="models/util/solidlayer.json", origin="1200 80 0", size="400 60",
                                 color="1 0 0", pathdeform=True, pathdeformsource=200)]
            else:
                objects += [{"id": 200, "name": "floor", "model": "models/floor.mdl", "origin": "0 -4.5 0", "scale": "9 0.05 9", "visible": True},
                            dict(values('layer', 'light'), id=201, name="light", light="lspot", origin="0 -4 0", angles="0 0 -1.57", intensity=9, radius=3),
                            dict(values('layer', 'sprite'), id=202, name="sprite", sprite="materials/spot.json", origin="3 -3.5 1")]
            scene = write_scene('panels_%s_%d' % (kind, written), objects, files, perspective=kind == 'deep')
            if kind == 'deep':
                cube_model(scene, 'floor', 'materials/floor')
            images.append(render(scene, 45, 1 / 30, scene + '.png', size='1920x1080'))
        rows, places = np.nonzero(np.abs(images[0] - images[1]).max(2) > 12)
        seen.append((kind, len(rows), int((images[0].max(2) > 30).sum()), (int(np.median(places)), int(np.median(rows))) if len(rows) else None))
    check('panel defaults', all(count == 0 and drawn > 20000 for _, count, drawn, _ in seen),
          '%d elements, ' % len(elements) + ', '.join('%s: %d of %d lit pixels differ%s' % (k, n, d, ' around %d %d' % at if at else '') for k, n, d, at in seen))


def particle_defaults():
    import particle_defaults as probe
    boxes = {}
    for kind, cells in (('flat', probe.FLAT), ('deep', probe.DEEP)):
        scene = WORK + '/particle_defaults_' + kind
        make('particle_defaults.py', scene, kind)
        image = render(scene, 60, 1 / 30, scene + '.png', size='1920x1080')
        for cell, box in zip(cells, probe.cells_of(image, kind)):
            boxes[kind, cell[0]] = box
    dark = boxes['flat', 'colour change, no end'][4]
    widths = {key: box[1] - box[0] if box else 0 for key, box in boxes.items()}
    ok = max(dark) < 20 and 380 < widths['flat', 'sphere, no distance'] < 530 and 400 < widths['flat', 'box, no distance'] < 530
    ok = ok and 130 < widths['deep', 'sphere, no distance'] < 250 and 130 < widths['deep', 'box, no distance'] < 250
    ok = ok and widths['deep', 'box from the side, no directions'] > 280
    check('particle defaults', ok, 'end colour %d %d %d (0 0 0), widths %s' % (*dark, ', '.join('%s %s %d' % (*key, width) for key, width in widths.items() if 'no d' in key[1])))


SCRIPT_LIGHT = """'use strict';
let frame = 0;
export function update (value) { if (++frame === 3) { CODE } return value; }
"""


def script_lights():
    lamp = {"id": 30, "name": "lamp", "light": "lspot", "origin": "2 4 3", "angles": "0 0 -1.2", "color": "1 0.9 0.8", "intensity": 4.0, "radius": 14.0,
            "exponent": 1.0, "innercone": 40.0, "outercone": 60.0, "castshadow": True, "visible": True}
    makes = "thisScene.createLayer (%s);" % json.dumps({k: v for k, v in lamp.items() if k != 'id'})
    turns = "thisScene.getLayer ('lamp').light = 'lspot';"
    seen = {}
    for shader in ('generic4', 'generic3'):
        files = {"materials/%s/mat.json" % name: {"passes": [{"shader": shader, "blending": "normal", "cullmode": "normal", "depthtest": "enabled", "depthwrite": "enabled",
                                                              "combos": {"LIGHTING": 1}, "textures": ["util/white"]}]} for name in ('floor', 'box')}
        models = [{"id": 1, "name": "floor", "model": "models/floor.mdl", "origin": "0 -2 0", "scale": "9 0.05 9", "visible": True},
                  {"id": 2, "name": "box", "model": "models/box.mdl", "origin": "0 0 0", "castshadow": True, "visible": True}]
        for label, lights, code in (('file', [lamp], ''), ('made', [], makes), ('legacy', [dict(lamp, light="point")], turns), ('tube', [dict(lamp, light="ltube")], turns)):
            host = {"id": 9, "name": "host", "origin": "0 0 0", "visible": {"script": SCRIPT_LIGHT.replace('CODE', code), "value": True}}
            scene = write_scene('lights_%s_%s' % (shader, label), models + lights + [host], files, perspective=True, ambientcolor="0.1 0.1 0.1", skylightcolor="0.1 0.1 0.1")
            for name in ('floor', 'box'):
                cube_model(scene, name, 'materials/' + name)
            seen[shader, label] = render(scene, 14, 1 / 30, scene + '.png', size='960x540')
        if shader == 'generic4':
            first, second = (dict(lamp, id=30 + i, name="cookie%d" % i, origin="0 6 0", angles="0 0 -1.57", usecookie=True, cookie="cookie/flashlight%d" % (i + 2),
                                  visible=i == 0) for i in (0, 1))
            swap = "thisScene.getLayer ('cookie0').visible = false; thisScene.getLayer ('cookie1').visible = true;"
            adds = "thisScene.createLayer (%s);" % json.dumps(dict({k: v for k, v in second.items() if k != 'id'}, visible=True))
            for label, lights, code in (('file', [dict(second, visible=True)], ''), ('switched', [first, second], swap), ('made', [], adds), ('first', [first], '')):
                host = {"id": 9, "name": "host", "origin": "0 0 0", "visible": {"script": SCRIPT_LIGHT.replace('CODE', code), "value": True}}
                scene = write_scene('cookies_' + label, models[:1] + lights + [host], files, perspective=True)
                cube_model(scene, 'floor', 'materials/floor')
                seen['cookie', label] = render(scene, 14, 1 / 30, scene + '.png', size='960x540')
    others = np.abs(seen.pop(('cookie', 'first')) - seen['cookie', 'file']).mean()
    apart = {key: np.abs(image - seen[key[0], 'file']).mean() for key, image in seen.items() if key[1] != 'file'}
    lit = min(seen[shader, 'file'].mean() for shader in ('generic4', 'generic3'))
    check('script lights', lit > 8 and others > 0.5 and max(apart.values()) < 0.05, 'mean brightness %.1f, apart from the file\'s: %s' % (lit, ', '.join('%s %s %.2f' % (*k, v) for k, v in apart.items())))


GROUP = """'use strict';
let frame = 0;
export function update (value) { if (++frame === 3) { CODE } return value; }
"""


def light_slots():
    lit = {"blending": "normal", "cullmode": "normal", "depthtest": "enabled", "depthwrite": "enabled", "combos": {"LIGHTING": 1}, "textures": ["util/white"]}
    box = {"id": 1, "name": "box", "model": "models/box.mdl", "origin": "0 0 0", "scale": "2 2 2", "visible": True}
    sun = {"id": 2, "name": "sun", "light": "ldirectional", "origin": "0 5 0", "angles": "0 0.4 -1", "color": "1 1 1", "intensity": 1.0, "castshadow": True, "visible": True}
    second = dict(sun, id=3, name="second", castshadow=False, angles="0 0.8 -0.3")
    wall = dict(box, id=5, name="wall", origin="0 0 -3", scale="12 8 0.5")
    volume = dict(sun, id=4, light="lpoint", origin="0 0 0", radius=4.0, density=2.0, intensity=3.0, castvolumetrics=True)
    source = solid(6, "0 0 -5", "4 4", color="0 0 0", visible=False)
    reader = {"id": 7, "name": "reader", "image": "models/reader.json", "origin": "-8 4 -2", "size": "1 1", "visible": True, "dependencies": [6]}

    def shot(label, objects, frame=8, args=(), shader='generic3', **general):
        files = {"materials/box/mat.json": {"passes": [dict(lit, shader=shader)]}, "models/reader.json": {"material": "materials/reader.json", "width": 256, "height": 256},
                 "materials/reader.json": {"passes": [{"shader": "genericimage2", "blending": "normal", "textures": ["_rt_imageLayerComposite_6_a"]}]}}
        scene = write_scene('slots_' + label.replace(' ', '_'), objects, files, perspective=True, ambientcolor="0.2 0.2 0.2", skylightcolor="0.2 0.2 0.2", **general)
        cube_model(scene, 'box', 'materials/box')
        return render(scene, frame, 1 / 30, scene + '.png', size='960x540', args=args).mean()

    dark = shot('no light', [box])
    hidden = shot('hidden', [box, dict(sun, visible=False)], lightconfig={"directional": 1})
    one, both = (shot('%d lights' % len(suns), [box, *suns], lightconfig={"directional": 2}) for suns in ([second], [sun, second]))
    casting = [shot('casting %d' % count, [dict(box, castshadow=True), wall, sun, dict(second, castshadow=True)], args=('--shadows', 'high'),
                    shader='generic4', lightconfig={"directional": 2, "directionalshadow": count}) for count in range(3)]
    first, later = (shot('volume %d' % frame, [volume], frame) for frame in (1, 8))
    behind = shot('volume behind', [source, volume, reader])
    forced = shot('forced', [dict(box, visible=False)], args=('--enable-object', 'box'))
    check('light slots', dark > 1 and abs(hidden - dark) < 0.05 and one > dark + 0.5 and both > one + 0.5 and np.ptp(casting) < 0.1
          and first > 1 and abs(first - later) < 0.05 and abs(behind - later) < 0.05 and abs(forced - dark) < 0.05,
          'no light %.1f, hidden %.1f, one %.1f, both %.1f, casting %.1f %.1f %.1f, volume %.1f then %.1f, behind a hidden layer %.1f, forced %.1f'
          % (dark, hidden, one, both, *casting, first, later, behind, forced))


def bent_places():
    points = [{"position": p, "mode": 0} for p in ("-200 0 0", "200 0 0")]
    files = {"materials/bent.json": {"passes": [{"shader": "genericimage4", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled",
                                                 "depthwrite": "disabled", "textures": ["util/white"]}]},
             "models/bent.json": {"material": "materials/bent.json", "width": 400, "height": 80}}
    group = {"id": 7, "name": "group", "origin": "0 400 0", "angles": "0 0 1", "scale": "1 1 1", "visible": True}
    bent = {"id": 9, "name": "bent", "origin": "60 20 0", "visible": True, "parent": 7, "pathdeform": True, "pathdeformsource": 8, "size": "400 80", "color": "1 1 1"}
    text = dict(bent, text="MMMMMMMMMMMM", font="systemfont_arial", pointsize=24.0, horizontalalign="center", verticalalign="center")
    seen = {}
    for label, layer in [('image', dict(bent, image="models/bent.json"))] + [('text %d' % mode, dict(text, pathdeformmode=mode)) for mode in (0, 3)]:
        line = {"id": 8, "name": "path", "origin": "1200 500 0", "angles": "0 0 1.5708", "scale": "1 1 1", "visible": True, "path": {"closed": False, "points": points}}
        scene = write_scene('bent_' + label.replace(' ', '_'), [group, line, layer], files)
        rows, columns = np.nonzero(render(scene, 10, 1 / 30, scene + '.png', size='1920x1080')[..., 1] > 100)
        seen[label] = (columns.mean(), 1080 - rows.mean(), np.ptp(columns), np.ptp(rows)) if len(rows) else (0, 0, 0, 0)
    # the layer's own origin turns with the path: 60 20 becomes -20 60
    check('bent places', all(abs(x - 1180) < 45 and abs(y - 560) < 45 and high > 2 * wide for x, y, wide, high in seen.values()),
          ', '.join('%s at %d %d' % (k, *v[:2]) for k, v in seen.items()) + ' (1180 560)')


def puppet_effect():
    lit = {"shader": "genericimage4", "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
           "combos": {"LIGHTING": 1}}
    vertices = [{"id": i, "position": "%d %d 0" % (x - 128, y - 64), "offset": "0 0 0", "uvs": "%g %g" % (x / 256, 1 - y / 128),
                 "indices": "1 0 0 0" if x == 256 else "0 0 0 0", "weights": "1 0 0 0"}
                for i, (x, y) in enumerate([(0, 0), (128, 0), (0, 128), (128, 128), (256, 0), (256, 128)])]
    bones = [{"name": name, "origin": "0 0 0", "angles": "0 0 0", "parent": i - 1, "priority": 3 * i, "id": i} for i, name in enumerate(("root", "arm"))]
    puppet = {"texture": "materials/puppet", "material": "puppet", "vertices": vertices, "faces": [[0, 1, 2], [1, 3, 2], [1, 4, 3], [4, 5, 3]],
              "facepriorities": [0, 0, 1, 1], "virtualshadowgeometry": True, "bones": bones}
    files = {"materials/wall.json": {"passes": [dict(lit, textures=["util/white"])]}, "materials/puppet.json": {"passes": [dict(lit, textures=["puppet"])]},
             "materials/puppet.png": Image.new('RGBA', (256, 128), (60, 210, 80, 255)),
             "models/wall.json": {"material": "materials/wall.json", "width": 1920, "height": 1080},
             "models/puppet.json": {"version": "PUED0003", "skinning": True, "puppet": puppet},
             "models/layer.json": {"material": "materials/puppet.json", "puppet": "models/puppet.mdl", "width": 256, "height": 128}}
    light = {"id": 3, "name": "light", "light": "ldirectional", "origin": "900 500 400", "angles": "30 20 0", "radius": 2000.0, "intensity": 2.0,
             "color": "1 1 1", "visible": True, "castshadow": True, "cascadedistance0": 1500.0, "cascadedistance1": 3000.0, "cascadedistance2": 6000.0}
    neutral = {"file": "effects/opacity/effect.json", "id": 90, "name": "", "visible": True, "passes": [{"constantshadervalues": {"alpha": 1.0}}]}
    seen = {}
    for label, more in (('plain', {}), ('effect', {"effects": [neutral]}), ('no shadow', {"castshadow": False})):
        layers = [{"id": 1, "name": "wall", "image": "models/wall.json", "origin": "960 540 0", "size": "1920 1080"},
                  dict({"id": 2, "name": "puppet", "image": "models/layer.json", "origin": "960 540 150", "scale": "3 3 3", "size": "256 128",
                        "visible": True, "castshadow": True, "puppetshadowdepth": 0.05}, **more), light]
        scene = write_scene('puppet_' + label.replace(' ', '_') + '_depth', layers, files, ambientcolor="0.1 0.1 0.1", skylightcolor="0.1 0.1 0.1",
                            lightconfig={"directional": 1, "directionalshadow": 1})
        tool('tex', scene + '/materials/puppet.png', scene + '/materials/puppet.tex')
        tool('mdl', scene + '/models/puppet.json', scene + '/models/puppet.mdl', scene + '/materials/puppet.png')
        seen[label] = render(scene, 20, 1 / 30, scene + '.png', args=('--shadows', 'high'))
    apart, shadow = (np.abs(seen['plain'] - seen[label]).mean() for label in ('effect', 'no shadow'))
    check('puppet, effect', apart < 0.2 and shadow > 0.5, 'apart %.2f, its shadow makes %.2f' % (apart, shadow))


def copied_group():
    group = {"id": 2, "name": "group", "image": "models/util/composelayer.json", "origin": "480 540 0", "size": "400 400",
             "effects": [{"file": "effects/opacity/effect.json", "id": 90, "name": "", "passes": [{"constantshadervalues": {"alpha": 0.5}}]}]}
    child = solid(3, "0 0 0", "600 200", parent=2)
    makes = "thisScene.createLayer (%s);" % json.dumps({k: v for k, v in child.items() if k != 'id'})
    copies = "thisScene.duplicateLayer ('group').origin = new Vec3 (1440, 540, 0);"
    seen = {}
    for label, layers, code, middle_x in (('file', [group, child], '', 480), ('made', [group], makes, 480), ('copied', [group, child], copies, 1440)):
        host = {"id": 9, "name": "host", "origin": "0 0 0", "visible": {"script": GROUP.replace('CODE', code), "value": True}}
        scene = write_scene('group_' + label, layers + [host], clearcolor="0 0 0")
        image = render(scene, 10, 1 / 30, scene + '.png', size='1920x1080')
        seen[label] = (int(image[540, middle_x, 0]), int(image[540, middle_x - 250, 0]))
    check('copied group', all(abs(inside - 128) < 4 and outside < 4 for inside, outside in seen.values()),
          ', '.join('%s %d %d' % (k, *v) for k, v in seen.items()) + ' (inside 128, past the edge 0; beside the group: 255 255)')


def picture_files(shader='genericimage2'):
    plain = {"shader": shader, "blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled"}
    if shader == 'genericimage4':
        plain["combos"] = {"LIGHTING": 0}
    vertices = [{"id": i, "position": "%d %d 0" % ((x - 128) // 2, (y - 128) // 2), "offset": "0 0 0", "uvs": "%g %g" % (x / 256, 1 - y / 256),
                 "indices": "0 0 0 0", "weights": "1 0 0 0"} for i, (x, y) in enumerate([(0, 0), (256, 0), (0, 256), (256, 256)])]
    puppet = {"texture": "materials/pic", "material": "pic", "vertices": vertices, "faces": [[0, 1, 2], [1, 3, 2]], "facepriorities": [0, 0],
              "bones": [{"name": "root", "origin": "0 0 0", "angles": "0 0 0", "parent": -1, "priority": 0, "id": 0}]}
    return {"materials/pic.json": {"passes": [dict(plain, textures=["pic"])]}, "materials/pic.png": Image.new('RGBA', (256, 256), (240, 120, 30, 255)),
            "models/pic.json": {"material": "materials/pic.json", "width": 256, "height": 256},
            "models/puppet.json": {"version": "PUED0003", "skinning": True, "puppet": puppet},
            "models/doll.json": {"material": "materials/pic.json", "puppet": "models/puppet.mdl", "width": 256, "height": 256}}


def picture_scene(name, layers, files, **general):
    scene = write_scene(name, layers, files, **general)
    tool('tex', scene + '/materials/pic.png', scene + '/materials/pic.tex')
    tool('mdl', scene + '/models/puppet.json', scene + '/models/puppet.mdl', scene + '/materials/pic.png')
    return scene


def hidden_buffer():
    files = picture_files('genericimage4')
    layers = [solid(90, "960 850 0", "1920 300", color="0.2 0.5 0.9")]
    for i, more in enumerate(({"colorBlendMode": 9}, {}, {"image": "models/doll.json"}, {"image": "models/doll.json", "colorBlendMode": 9})):
        x, name = 240 + 480 * i, "models/reader%d.json" % i
        files["materials/reader%d.json" % i] = {"passes": [{"shader": "genericimage2", "blending": "normal", "textures": ["_rt_imageLayerComposite_%d_a" % (i + 1)]}]}
        files[name] = {"material": "materials/reader%d.json" % i, "width": 256, "height": 256}
        layers.append(dict({"id": i + 1, "name": "h%d" % i, "image": "models/pic.json", "origin": "%d 850 0" % x, "size": "256 256", "visible": False}, **more))
        layers.append({"id": i + 20, "name": "r%d" % i, "image": name, "origin": "%d 300 0" % x, "size": "300 300", "visible": True, "dependencies": [i + 1]})
    fog = {"fogdistance": True, "fogdistancestart": 0.0, "fogdistanceend": 10.0, "fogdistancestartdensity": 0.6, "fogdistanceenddensity": 0.6,
           "fogdistancecolor": "0 0 1"}
    apart = {}
    for label, general in (('clear', {}), ('fog', fog)):
        image = render(picture_scene('hidden_buffer_' + label, layers, files, **general), 10, 1 / 30, WORK + '/hidden_buffer_%s.png' % label, size='1920x1080')
        apart[label] = [float(np.abs(image[660:900, x - 120:x + 120] - (240, 120, 30)).max()) for x in (240, 720, 1200, 1680)]
    check('hidden buffer', max(sum(apart.values(), [])) < 4, 'furthest from the picture: ' + '; '.join('%s %s' % (k, ' '.join('%.0f' % v for v in w)) for k, w in apart.items()))


MAKES_LAYER = """'use strict';
let frame = 0;
export function update (value) {
    if (++frame === 5) thisScene.createLayer (CONFIG);
    return value;
}
"""


def created_emitter():
    system = {"id": 7, "name": "p", "particle": "particles/p.json", "origin": "960 540 0", "scale": "2 2 1", "angles": "0 0 0", "visible": True,
              "dependencies": [{"id": 1, "index": 0, "type": "emitterimage"}]}
    host = {"id": 9, "name": "host", "origin": "0 0 0", "visible": {"value": True, "script": MAKES_LAYER.replace('CONFIG', json.dumps(system))}}
    files = dict(picture_files(), **{
        "particles/p.json": {"emitter": [{"id": 1, "name": "layerimage", "rate": 4000}], "renderer": [{"name": "sprite"}], "material": "materials/dot.json",
                             "initializer": [{"name": "lifetimerandom", "min": 1000, "max": 1000}, {"name": "sizerandom", "min": 14, "max": 14}],
                             "operator": [], "maxcount": 4000},
        "materials/dot.json": {"passes": [{"blending": "translucent", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                                           "shader": "genericparticle", "textures": ["particle/halo"]}]}})
    source = {"id": 1, "name": "source", "image": "models/pic.json", "origin": "300 300 0", "size": "256 256", "visible": False}
    image = render(picture_scene('created_emitter', [source, host], files), 60, 1 / 30, WORK + '/created_emitter.png', size='1920x1080')
    lit = int((image.max(2) > 40).sum())
    check('created emitter', lit > 20000, 'lit pixels %d (0 without the picture)' % lit)


def tinted_puppet():
    neutral = [{"file": "effects/opacity/effect.json", "id": 90, "name": "", "visible": True, "passes": [{"constantshadervalues": {"alpha": 1.0}}]}]
    doll = {"id": 1, "name": "doll", "image": "models/doll.json", "origin": "960 540 0", "size": "256 256", "scale": "3 3 3", "alpha": 0.5, "color": "0.5 1 1",
            "visible": True}
    seen = [middle(render(picture_scene('tinted_puppet_' + label, [dict(doll, **more)], picture_files('genericimage4')), 10, 1 / 30,
                          WORK + '/tinted_puppet_%s.png' % label)) for label, more in (('plain', {}), ('effect', {"effects": neutral}))]
    check('tinted puppet', np.abs(seen[0] - seen[1]).max() < 3 and seen[0].max() > 40, 'colour %s, with an effect %s' % tuple(np.round(v).astype(int) for v in seen))


def reflection_offset():
    files = {"materials/floor/mat.json": {"passes": [{"shader": "generic2", "blending": "normal", "cullmode": "nocull", "depthtest": "enabled", "depthwrite": "enabled",
                                                      "combos": {"REFLECTION": 1}, "constantshadervalues": {"Color": "0 0 0"}, "textures": ["util/white"]}]},
             "materials/spot.json": {"passes": [{"shader": "billboard4", "blending": "translucent", "cullmode": "nocull", "depthtest": "enabled",
                                                 "depthwrite": "disabled", "combos": {"SPRITE": 1, "LIGHTING": 0}, "textures": ["util/white"]}]}}
    layers = [{"id": 2, "name": "floor", "model": "models/floor.mdl", "origin": "0 -5.5 0", "scale": "9 9 9", "visible": True},
              {"id": 3, "name": "sprite", "sprite": "materials/spot.json", "origin": "0 1.5 0", "scale": "1 1 1", "visible": True}]
    scene = write_scene('reflection_offset', layers, files, perspective=True)
    cube_model(scene, 'floor', 'materials/floor')
    column = render(scene, 20, 1 / 30, scene + '.png')[:, 960, 0] > 5
    half = column.size // 2
    itself, mirrored = (np.flatnonzero(part).mean() for part in (column[:half][::-1], column[half:]))
    check('reflection offset', 6 < mirrored - itself < 12, '%.1f rows below the mirror image (live WE 9; the other way -9)' % (mirrored - itself))


def one_key_clip():
    import compile_skel
    import skel_fbx
    rows = {}
    for label, layer in (('rest', []), ('posed', [{"id": 50, "name": "a", "animation": 1, "additive": False, "blend": 1.0, "rate": 1.0, "visible": True}])):
        rig = {"id": 2, "name": "rig", "model": "models/rig.mdl", "origin": "0 -1.5 0", "visible": True, "animationlayers": layer}
        scene = write_scene('one_key_' + label, [rig], {"materials/mat.json": {"passes": [{"shader": "generic4", "blending": "normal", "cullmode": "nocull",
                                                                                          "combos": {"LIGHTING": 0}, "textures": ["util/white"]}]}}, perspective=True)
        os.makedirs(scene + '/models')
        with open(scene + '/models/rig.fbx', 'wb') as fbx:
            fbx.write(skel_fbx.build(compile_skel.strip_scene(compile_skel.chain(3), {'pose': {'b1': {'R': [(0, 0, 0, 40)]}}}), binary=True))
        json.dump({"skinning": True}, open(scene + '/models/rig.json', 'w'))
        tool('skelmdl', scene + '/models/rig.fbx', scene + '/models/rig.mdl', 'materials')
        rows[label] = np.flatnonzero((render(scene, 20, 1 / 30, scene + '.png')[..., 0] > 100).any(0))
    check('one key clip', rows['rest'].size > 20 and rows['posed'].min() < rows['rest'].min() - 60,
          'left edge at %d, posed at %d' % (rows['rest'].min(), rows['posed'].min()))


CHECKS = [('fluidsimulation', fluid), ('fur4', fur), ('foliage shadow', shadow_sway), ('layerimage', layerimage),
          ('solid zero size', solid_zero_size), ('animated, no sheet', animated_no_sheet), ('view vectors', view_vectors),
          ('auto projection', auto_projection), ('effect visible script', effect_visible_script), ('rad2deg script', angle_script_units),
          ('fog explicit combo', fog_explicit_combo), ('blur preview bind', blur_preview_bind), ('second renderer', second_renderer),
          ('model constant anim', model_constant_animation), ('script start', script_start), ('layer behind', layer_behind),
          ('a2c transparent', a2c_transparent), ('additive group', additive_group), ('user picture', user_picture),
          ('text filled later', text_filled_later), ('old camera path', old_camera_path), ('animate getter', animate_getter), ('created layer', created_layer),
          ('camera from event', camera_from_event), ('layers from event', layers_from_event), ('duplicate, moved', duplicate_moved),
          ('script model phases', script_model_phases), ('blend in group', blend_in_group), ('path ribbon', path_ribbon),
          ('mask is no picture', mask_is_no_picture), ('mirrored sprite', mirrored_sprite), ('script canvas', script_canvas),
          ('refused ssao', refused_ssao), ('script members', script_members), ('particle options', particle_options), ('copied references', copied_references), ('layer id again', layer_id_again), ('destroyed layers', destroyed_layers), ('missing cookie', missing_cookie),
          ('sorted blend modes', sorted_blend_modes), ('blended, no depth', blended_no_depth), ('hidden puppet', hidden_puppet),
          ('panel defaults', panel_defaults), ('particle defaults', particle_defaults), ('script lights', script_lights),
          ('bent places', bent_places), ('puppet, effect', puppet_effect), ('copied group', copied_group),
          ('hidden buffer', hidden_buffer), ('created emitter', created_emitter), ('tinted puppet', tinted_puppet),
          ('reflection offset', reflection_offset), ('one key clip', one_key_clip), ('light slots', light_slots)]


def run(entry):
    name, function = entry
    try:
        function()
    except Exception as error:
        check(name, False, 'error: %s' % error)


def main():
    only = [a.split('=', 1)[1] for a in sys.argv if a.startswith('--only=')]
    unknown = [name for name in only if name not in dict(CHECKS)]
    if unknown:
        os.rmdir(WORK)
        sys.exit('no such check: %s\nthere are:\n  %s' % ('; '.join(unknown), '\n  '.join(name for name, _ in CHECKS)))
    os.makedirs(WORK + '/bin')
    shutil.copy(BINARY, WORK + '/bin/lwe-check-bin')
    sys.path.insert(0, PROBES)
    with ThreadPoolExecutor(int(os.environ.get('JOBS', 3))) as pool:
        list(pool.map(run, [c for c in CHECKS if not only or c[0] in only]))
    if '--keep' not in sys.argv:
        shutil.rmtree(WORK, ignore_errors=True)
    else:
        print('kept', WORK)
    print('render features: %s' % ('FAIL (%s)' % ', '.join(failures) if failures else 'PASS'))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())

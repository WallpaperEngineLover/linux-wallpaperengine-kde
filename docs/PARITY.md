# Identical to Wallpaper Engine

The goal of this fork is that a wallpaper looks and behaves here like it does in Wallpaper Engine 2.9. Where the engine has
a counterpart in `wallpaper64.exe` (2.9.74), the code is a port of that function and not a guess, and the results were
compared with the real Wallpaper Engine running under Wine (and on a real Windows VM) on close to 300 Workshop wallpapers.
These parts follow Wallpaper Engine one to one:

Scene layout and camera:

- Draw order is the `scene.json` array order, groups and locators only nest (a child shows only while every group above it shows), layers under a compose or passthrough layer are drawn into its buffer.
- Object transforms (parent chain, Euler order, alignment anchors, auto size, crop offset), the quad a layer draws and its half texel inset.
- Scaling modes (default fill, fit, stretch, center), alignment, zoom and offset, and rendering at each monitor's own pixel size like Wallpaper Engine's per monitor DPI awareness.
- Camera objects and camera paths, camera shake, camera fade, zoom, the scene camera that scripts can read and set, perspective cameras (3D scenes and perspective layers), fullscreen layers, fog by distance and height.
- Path objects: layers and particles that follow a path, and images and text bent along one.
- Mouse parallax (formula, smoothing, per layer depth, wallpaper position), including that it only exists in orthographic scenes, and the cursor as Wallpaper Engine hands it to scenes, scripts and shaders (per monitor, unclamped).

Rendering:

- Effects: pass and buffer setup, buffer sizes and sharing, conditions, blend and depth state rules (translucent and additive never write depth, `normal` replaces, alpha only written into layer buffers), the composite buffers of layers, the 6x6 yellow and black checker for textures it cannot load.
- Shaders: Wallpaper Engine's shader dialect and its `#require` modules, combos and their defaults, constants, material overrides and uniform layout, translated to GLSL, with the texture slot, format and mask component combos it sets.
- Textures: `.tex` containers and formats (TEXV 4 and 5, TEXI, TEXB 3 and 4 with their conditions, sprite sheets, LUT volumes, video payloads) and how each is uploaded.
- Post processing: LDR and HDR bloom with Wallpaper Engine's own `util` materials, the combine passes (including its HDR scRGB output), color options, image filters, LUTs, flip, and the camera fade, in its order.
- Lighting: the old four slot point lights, the LightingV1 modules (point, spot, tube, directional) with cookies and shadow maps, volumetric light, planar reflections and the mip mapped frame buffer, plus 2.9's lighting for many lights, soft shadows (`--pcss`) and ambient occlusion (`--ssao`).
- Particles: emitters, initializers, operators and forces up to 2.9 (boids, collisions with shapes and 3D models, remap, turbulence, vortex, control point attraction, ...), child systems and their inheritance, control points, prewarm, ropes and trails, sprite sheets, orientation and culling, emitters that read an image layer.
- Text: sizing (`pointsize * 300 / 72`), HarfBuzz shaping with Wallpaper Engine's font fallback list, MSDF outline, blur and shadow, wrapping and ellipsis, anchors and backgrounds, colour glyphs, blend modes and effects on text.
- 3D models: skinning and morphs on the GPU, vertex colours, root motion, frustum culling and shadow casting, and sprites that face the camera.
- Puppets (2D characters): `.mdl` parsing, animation layers with their blending and fades, additive layers, bone physics, IK and rope chains, constraint blend rules, bone alpha, morph targets, clipping masks, hit boxes, draw order tracks, appearances, animation state machines and blend animations, and the script bone API.
- Video wallpapers and video textures: when a texture video plays, pauses and loops, and the `IVideoTexture` object of scripts.
- Depth: scenes draw with a reversed 0 to 1 depth range like Wallpaper Engine's float depth buffer (needs `ARB_clip_control` or GL 4.5, `LWE_FORWARD_DEPTH=1` switches it off), and the jitter of volumetric light matches Wallpaper Engine's bit for bit on most pixels.

Sound:

- Sound objects: play modes (single, random, loop) and their timers, gain, spatialization, distance model, and what a volume change starts or stops.
- The sound mixer: the levels, panning, gain smoothing, gapless loops and linear resampling of 2.9's miniaudio, the resampler and the gain smoothing bit identical to miniaudio 0.11.22. The headphone (HRTF) renderer is the one of Wallpaper Engine 2.8 (OpenAL Soft 1.21.1), which 2.9 dropped; `--hrtf off` turns it off.
- The audio spectrum that visualizers read: the same capture, FFT, band folding and smoothing, and the raw 128 band feed web wallpapers get.

SceneScript and properties:

- Scripts run on V8 with Wallpaper Engine's own `baseclasses.js` and `jsmodules`, so `Vec3`, `WEMath` and friends behave like the originals, and every script API object (layers, effects and materials, animations and animation layers, text, particle instances, model data, camera, `engine`, `input`, `thisScene`) has the members of the real thing in the same order.
- Script semantics: `init()` timing, `applyUserProperties()` with the same first call and keys, angles in degrees, timers, cursor events with propagation, hit boxes and local positions, `createLayer` and `destroyLayer`, `localStorage` in the same file format and location logic.
- User properties apply live without a reload, and scripts, animations and bindings on scene settings, object properties and effect constants work like Wallpaper Engine's.
- Wallpaper files with values of the wrong type are read the way Wallpaper Engine's JSON loader reads them where it ignores them (the default applies), and where it would abort the engine just doesn't crash.
- Presets and wallpapers that depend on another Workshop item.

Desktop behavior:

- Pause rules: fullscreen, maximized and focused windows pause per monitor by Wallpaper Engine's rules (minimized and other desktop windows do not count), with its defaults.
- Frame pacing: the FPS limit shares a one second budget between the frames of that second like Wallpaper Engine's main loop (`--frame-limiter fixed` brings back a fixed sleep per frame).
- Playlists: with `videosequence` a video plays once and its end advances the playlist, `playintro` plays the first item once at startup, and an item that fails to load is skipped for that round only. Besides `timer`, playlists in `daytime` mode (each item has an end time of day), `dayofweek` mode (items share the days of the week, starting with the locale's first day) and `logon` mode (the next item once per login session) are followed, 2.9's day and night playlists switch between their two lists by fixed times, by the sun at a stored place or by the desktop's light or dark theme, and a playlist setting `transition` to `random` picks one of the transitions below for each switch.
- Stretch (span) groups: one wallpaper over the bounding box of several monitors, cursor included, pixel identical to Wallpaper Engine's stretch layout.
- Web wallpapers run on CEF 156 with its property, audio and file API.

Everything not listed here, or listed under [Limitations](../README.md#limitations), is either [specific to this fork](../README.md#what-this-fork-adds) or not a copy yet.

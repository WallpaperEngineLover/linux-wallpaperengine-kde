# Wallpaper editor (`lwe-editor`)

A Qt 6 editor for scene wallpapers. It is an experiment next to the engine: it reads and writes the same project folders and
`scene.pkg` files as Wallpaper Engine's own editor, and draws the scene with this engine.

## Build and run

```
cmake -S . -B build                            # needs Qt 6 Widgets and OpenGLWidgets development files (-DLWE_DISABLE_EDITOR=ON skips the editor)
cmake --build build --target lwe-editor
build/output/lwe-editor [project folder] [options]
```

The preview needs the engine binary (`linux-wallpaperengine`, looked for next to `lwe-editor`, or `--engine <path>`) and Wallpaper
Engine's assets folder (`--assets <folder>` or the `LWE_ASSETS_DIR` environment variable). Without them everything but the picture
works, and effects, presets and particle examples cannot be added.

## What it does

- **Edit > Change Project Settings**: title, scheme colour, preview picture (capture the preview or import a file), the scene's resolution and the Workshop details (description, tags, content rating). **View > Show Stats** draws the original's stats box (white, top right): the live preview's FPS, the texture memory of the project, the number of lights, expensive effects, and what the engine counted for the picture per frame (draw calls, primitives, shader programs, framebuffer copies, rendertarget changes). A row past its warning limit turns red, and *Automatically* shows only those rows. **Workshop > Workshop Rules** shows the rules (also once before the first *Share Wallpaper on Workshop*).
- **View > Show Debug**: *Particle Control Points*, *Hitboxes* and *Particle Collision* draw their shapes over the viewport (collision spheres, planes, quads and the scene bounds of the particle layers). The *Low FPS Simulation* button of the toolbar holds the live preview to 22 frames a second (the original's value). Composition layers nest three deep at most.
- **Open**: File > Open > Projects... (Ctrl+O) lists the projects of the projects folder with their previews and can delete one; the Workshop library, backup folder and any folder are further entries of the same menu.
- **Templates**: File > New > Wallpaper (scene) lists the installation's templates (the Flag one at the moment); the project is made from the template's files and *Edit > Template Wizard* asks for the picture the template shows.
- **Starting points**: *New wallpaper* makes a folder for it in the workspace (`~/.local/share/linux-wallpaperengine/editor/projects`,
  or `--workspace <folder>` / `LWE_EDITOR_WORKSPACE`). *Open from Workshop library* lists your installed scene wallpapers (Steam
  libraries are found like the engine finds them, `LWE_WORKSHOP_DIR` or `--workshop <folder>` add more), *Open from backup folder*
  lists the wallpapers of a we_manager backup (or opens one backed up wallpaper). A wallpaper from either is never edited in place: its
  `scene.pkg` is unpacked into a working copy in the workspace, the original is not touched, and opening it again offers to continue
  your copy or start over. *Open folder* takes a project folder (`scene.json` + `project.json`) or such a wallpaper folder.
- **Saving**: Save writes the working folder. A scene is written back in the dialect it was read in (old editor builds wrote doubles
  with 17 digits), so opening and saving changes nothing but what you edited; `project.json` is only rewritten when you change the title
  or a preview is added. Save as copies the project to a new folder. *Export wallpaper folder* writes `project.json`, `scene.pkg` (or the video) and a
  preview picture, the same layout as a Workshop item or a backup (checked on library wallpapers: opened, exported without edits and
  rendered, the engine's picture is identical to the original's). *Export scene.pkg* writes only the package. Unsaved changes are
  asked about before anything is replaced or the window closed.
- **Video wallpapers**: *New video wallpaper* takes a video file (copied into the new project folder: the folder is self contained, so what you
  upload to the Steam Workshop is exactly that folder), asks for a title and makes the `project.json` and a preview picture from a frame. The window then shows the *Video wallpaper*
  panel instead of the scene docks (the viewport shows a decoded frame; View > Live preview (F6) lets the engine play the video there): title, description, tags, content rating, scheme colour, what is known about the video, a slider and
  button to pick the frame the preview picture comes from, *Replace the video*. *Optimize the video* uses **we_manager's optimization**
  (it is not written again here): H.265 with the encoder that works on this machine, downscale to 4K / 1440p / 1080p / 720p, to one of your
  screens or to a size you type (fit or fill), a frame rate cap, *Remove the audio* (an H.265 video then only loses its sound track, no re-encode), a quality setting, keeping one or several parts of the video (a table of from / to times, `83.5` or `1:23.5`, the gaps are cut out), "Quick settings" (what Quick optimize does with we_manager's defaults), an optional copy of the original, and "Download ffmpeg" (we_manager's build) when the
  system has none; the result is shown
  with its size and replaces the video only when you accept. It needs `node` and we_manager (an installed we_manager copies its tool to
  `~/.local/share/we-manager/tools/` at every start; from a checkout `npm run build:video-cli` makes it, found next to this repository,
  or named by `LWE_VIDEO_OPTIMIZER`; we_manager's downloaded ffmpeg is used when the system has none). Library and backup video wallpapers open as
  working copies like scenes; save, save as and export work the same.
- **Web wallpapers**: *New web wallpaper* takes an HTML file and copies the folder it lies in (the page and what it loads; hidden files and
  links are left out, a home folder or more than 20000 files / 2 GB is refused, so keep the page in a folder of its own). A folder that
  already is a web wallpaper keeps its description, tags, rating and user properties. The panel has the title, description, tags, rating
  and scheme colour, *Choose the preview picture...* (any picture, saved as `preview.jpg`) and *User properties...*: the options the
  page reads through `wallpaperPropertyListener`, edited as the JSON of `general.properties` with a menu that adds a slider, checkbox,
  colour, drop-down list, text or label skeleton, and remarks about entries Wallpaper Engine's property panel will not show (they are
  written anyway). The page is drawn live by the engine (CEF, headless, shared-memory frames) as soon as the engine and the assets folder
  are known, straight from the project folder: saving a page file in any editor (or changing the properties or `project.json`) restarts
  it, and *Use the preview as the preview picture* takes the live picture for `preview.jpg`. The mouse over the picture is the engine's pointer (a page sees
  it move and click, a scene's parallax and cursor effects follow it while the live preview runs; a scene's click stays the editor's). The page itself is not edited here. Library and backup web wallpapers open as working copies; opening and exporting without edits gives the same
  files (21 of 21 library web wallpapers, hidden files aside) and an unedited `project.json` is never rewritten.
- **Wallpaper details** (File > Wallpaper details..., scenes; a video wallpaper has them in its panel): description, genre tags and content
  rating, written into `project.json`, which is what the Workshop publish dialog starts from.
- **Scene tree**: objects with their kind, a *Shown* checkbox, rename (F2), duplicate (Ctrl+D), delete, bring forward / send backward
  (Ctrl+Up / Ctrl+Down: later objects are drawn on top). Every change is one undo step (Ctrl+Z / Ctrl+Shift+Z).
- **Add**: image, puppet from an image (automatic mesh from the picture's alpha, a base and a tip bone and an optional looping sway),
  sound, solid layer, text, particle system, lights, an effect on the selected object (all 46 effects of the assets), a preset
  (74 variants: particles, rain, snow, fire, ...).
- **Properties**: the selected object's keys with typed editors (toggle, number, vector, colour, JSON); right click to add a common
  key or remove one. The *Effects* tab lists an effect's constants with their defaults and ranges, the *Scene settings* tab
  the scene's `general` and `camera` values.
- **Viewport**: the picture the engine draws. Click picks the topmost object, drag moves it, a corner handle resizes it around its
  origin. The toolbar's frame box chooses how many frames the engine runs before the picture; View > Live preview (F6) keeps the
  engine running and follows its pictures (a few dozen per second), an edit restarts it.

## The window

The window follows the original editor's layout and look (dark skin, the icon font of your Wallpaper Engine installation, loaded at run
time and never shipped; without it the icons are plain text). A start with nothing to open shows the **Welcome** window: *Create
Wallpaper* (click it, or drop a picture, video or `.html` file on it or on the main window), the recent wallpapers, *Use a Template*
(a new scene and the Add Asset window), *View all Projects* and the documentation.

- **Layers**: a row per object with an icon for its kind; the eye and the red cross are on the selected row (an eye-slash stays on a hidden
  one). Drag a row to change the drawing order. Right click: *Center*, *Rotate CW / CCW*, *Copy / Paste Transforms*, *Lock* (saved with the scene as `locktransforms`),
  *Copy / Paste all Effects*, *Duplicate*. *Add Asset* and an effect's *Add* open the original's picker windows (Gallery / List, search, folding groups).
- **Several layers**: Ctrl / Shift click picks rows; Delete and the Nudge keys (Alt+arrows) act on all of them, Ctrl+C / Ctrl+V copy and paste a layer inside the same wallpaper.
- **Scene options**: bloom, background and ambient colour, FOV, zoom, camera shake and parallax; everything else of `general` and `camera`
  is under *All settings*.
- **Properties**: the original's order for a layer (name, origin, angles, scale, blend mode, resolution, effects, tint, opacity, alignment,
  miscellaneous). A row's cog binds a user property, a **script** (a window with the original's template; *Compile* checks the syntax
  with `node --check` when Node.js is there) or a **timeline animation** (a table of keys with the animation's fps, length and mode). A text layer has its words as a field, a particle layer an *Edit* button that opens its file.
- **Camera layers**: *Edit > Add Camera* makes a camera layer with its path file. Its Properties have *Edit Camera POV* (the button reads *Exit Camera POV* while it is on): then a left drag in the viewport moves the camera layer's origin (1.2 scene units per pixel, against the drag, one Undo step), and *Paths* lists the path file's paths with Add and Edit (the camera path window: eye, centre, up, zoom and field of view keys per frame). The preview itself is not drawn through the camera.
- **Particle layers**: the *Particle System* block's Edit button opens the particle window (General, Renderers, Emitters, Initializers, Operators, Children, Control Points; the Add window lists the elements with the installation's names and descriptions; Apply and Close both keep the changes). *Layer Connections* connect an image layer to a *Layer image* emitter; the Opacity mask tile has *Paint*, which opens the brush window (Draw / Smooth, amount, size, opacity, hardness, show mask) and writes the mask as an 8 bit texture of the picture's size, or the folder button to pick a texture. Note: in the engine (and in Wallpaper Engine itself) a mask only takes effect when another layer has already loaded that texture.
- **Textures**: a texture of the Assets pane (an image icon) shows its picture, resolution, format and settings in the Properties pane; changing the format (R 8, RG 88, RGBA 8888, DXT5, DXT1), clamping, mipmaps or the point filter writes the texture again, *Export Texture File* saves the picture as a PNG and *Replace Texture* puts another picture in.
- **Bottom panes**: *Assets* (the project's folders; a double click enters one, `..` goes back, a right click offers *New Material*, which writes `materials/<name>.json` with one `generic4` pass and opens the **material form** in the Properties pane: the shader, its options, textures with Browse (a picture becomes `materials/<name>.tex`), the constants the shader reads with those options and the render states; it is read from the annotations of the shader files in Wallpaper Engine's assets, so it needs the assets folder; edits of a material, a texture or a path file are steps of Undo, and the files that come with an added layer, preset or effect are taken back with it), *Log* (clear, clear when the preview restarts, auto scroll) and *User Properties* (a scene's options for the wallpaper's property list: slider, checkbox, colour, combo box, text input, label; each row has the control an end user gets, and moving it previews the value in the engine without saving it; a layer's value is bound to one through its cog menu; changes of the definitions are not part of Undo). A particle layer's *Particle Instance* block (colour, opacity, playback rate, speed, size, count, lifetime, Reset) writes the layer's `instanceoverride`.
- **View**: mouse wheel zooms about the pointer, the middle button pans, *Reset Camera* comes back; *Preview Aspect Ratio* sets the shape
  of the desktop crop; grid, selection box, stats, desktop and phone crops are toolbar toggles.
- **File > Editor Settings** keeps *Enable autosaving* (on by default: a changed project with a folder is saved every minute) and the *Custom image editor path* (used by Edit with External Image Editor) next to the projects folder, the assets folder and the engine for the next start (an interactive start also
  looks for the assets in your Steam libraries); *File > Delete* removes a project of the workspace after asking.

## Publishing to the Steam Workshop

*File > Publish to the Steam Workshop...* exports the project into `<workspace>/.publish/<title>` (the same folder every time, an item id
an upload wrote into its `project.json` is kept there, so publishing again updates the item) and starts we_manager with
`--publish <folder>`, which opens its publish dialog on it. Without we_manager on the PATH (`LWE_WE_MANAGER` names its program) the
dialog tells you where the folder is.

*Export wallpaper folder* writes exactly what the Workshop takes: `project.json`, the wallpaper (`scene.pkg`, or the video file) and a
preview picture, nothing else, all real copies (nothing shares storage with the project). we_manager's **Publish a wallpaper...**
button (Workshop view) takes such a folder, checks it again, shows the title, description, tags, rating, resolution and visibility
(private by default) for you to confirm and uploads it. A scene needs a preview picture: it is made from the viewport's picture when
the engine and the assets are set, so export a scene with the preview on. Publishing again from the same folder updates the item
(the item's id is written to `project.json` as `workshopid`). Not checked against real Steam yet.

### Updating an uploaded wallpaper

- **Workshop > Update Wallpaper on Workshop** sends the open project to the Workshop item it already is (enabled once an id is known: an
  earlier upload from this project, or the `workshopid` its `project.json` carries). It asks first, then hands the export to we_manager's
  publish dialog, where title, description, change note and visibility are confirmed; the dialog updates the item (`updateItem`). If the
  item is not the user's own, we_manager makes a new item instead.
- **Workshop > Share Wallpaper on Workshop** on a project that has an item id asks *Update item* or *Upload as new item* (the new item
  drops the id from the export), so a share never updates an item silently.
- **Workshop > Choose From My Uploaded Wallpapers...** starts `we-manager --choose-upload`: a window with the user's own uploads (picture and
  name, the list of *Delete Workshop Uploads*). *Open in editor* finds the item's folder in the library (subscribes and downloads it when
  it is not on the disk, then asks to press the button again), and starts `lwe-editor <folder> --update-item <id>`: the folder opens as
  a working copy and the chosen id is written into its `project.json` (a stale or foreign `workshopid` a copy carries is replaced:
  398 of the 940 library items carry one and some name another item than their folder). Sharing from there updates that item.
  The editor opens in a new window, an already open editor is not reused. Not checked against real Steam.

## Workshop assets

Assets are single layers (or a few) and scripts that other people build into their own wallpapers. The Workshop menu hands everything that
needs Steam to we_manager (the editor never talks to Steam itself):

- **Workshop > Browse Assets on Workshop** (also the green *Browse Workshop* button of Add Asset) opens we_manager on the Workshop, filtered to
  assets (`we_manager --browse-assets [asset|script]`). What you subscribe to there shows up in **Add Asset** under *Workshop assets*: an
  asset pack with variants lists each of its layers on its own, one without puts all its layers in. The layers and the files they use
  (`contents/`) come into the project as one step of Undo; a file the project already has with other content is left as it is.
- **View > Enable Asset Creation** (asks once, like the original) shows **Workshop > Share Assets on Workshop** and, in the script window, **Workshop >
  Share Script on Workshop**. Share Assets asks what to share: layers (the ones without a parent, with everything hanging below them; with two or
  more you can offer each on its own as an asset pack) or one of the project's own effects, and a title. It writes the item into
  `<workspace>/.assets/<title>` (`project.json` with `category: "Asset"`, `assets.json` or `script.json`, `contents/` with the files the layers use
  that are not Wallpaper Engine's own, a preview picture) and opens we_manager's publish window on it. The first share asks for the asset sharing
  agreement and shows the Workshop rules. An item of this folder is also listed in Add Asset, so a share can be tried before it is uploaded.
- **Workshop > Delete Workshop Uploads** opens we_manager's window with your own uploads (`--delete-uploads`): pick one, confirm, it is removed
  from the Workshop for everybody. Not checked against real Steam: Steam's answer to the deletion is not readable (the same limit as the votes), so
  we_manager looks whether Steam still knows the item afterwards and says when it still shows it.

## Export (video), Camera preview, Clean Local Storage

- **File > Export > Video...**: format (the original's twelve: MP4 h.264, WMV, AVI, PNG sequence, FFmpeg MP4 h.264 / h.265, WEBM VP8 / VP9, GIF and
  three raw AVIs), size, FPS, bitrate, duration and blend time. The engine draws the scene one step of its clock per picture (`--screenshot-sequence`
  with `LWE_FIXED_TIMESTEP`, through the camera layers, no audio or mouse), the pictures after the end are blended into the first ones so the
  last picture runs into the first, and ffmpeg encodes them (the one of Edit > Editor Settings, the PATH, or the copy we_manager downloads). Which
  encoder is used is what that ffmpeg has (libx264, else openh264, else MPEG-4 ...).
- **Camera preview** (Scene options > Camera, also *View > Camera Preview*): the preview is drawn through the scene's camera layers with the
  camera's shake and parallax. Without it the picture is the editor's free view of the scene (camera layers off), which is where the layers
  are, so picking, dragging and the overlays line up. While it is on (and during *Edit Camera POV*, which always looks through the camera) the
  viewport only shows the picture and reports drags. A camera layer's origin in a 2D scene is measured from the middle of the scene
  (a new camera layer starts at `0 0 500`).
- **Edit > Clean Local Storage** removes what the scene's scripts stored with `localStorage` while the preview ran. The preview keeps those
  stores per project (`<data>/linux-wallpaperengine/editor-storage/<hash of the folder>`), so they survive restarts; the entry is greyed out
  while there is nothing stored.

## Command line

```
lwe-editor [folder] --add-image <png> --add-puppet <png> --save     edit a project without a window
lwe-editor --new <name> ...                                         start a new wallpaper in the workspace
lwe-editor --new-web <page.html> [--title <t>] ...                  start a web wallpaper from a page's folder
lwe-editor --new-video <file> [--title <t>] [--optimize] ...        start a video wallpaper (--optimize: we_manager's quick optimize)
lwe-editor <wallpaper folder> --export <folder>                     open (as a working copy) and export again
lwe-editor <project> --export-publish                               export into <workspace>/.publish/<title> and print the folder
lwe-editor <folder> --update-item <id>                              open it as the update of that Workshop item (we_manager's picker starts this)
lwe-editor --list-library                                           list the Workshop wallpapers and whether they can be edited
lwe-editor [folder] --select <id> --frame <n> --grab <png>          save a picture of the window (use QT_QPA_PLATFORM=offscreen)
lwe-editor ... --size <W>x<H> --left-tab <n> --bottom-tab <n>       window size and tabs for pictures
lwe-editor ... --add-asset-picture <png> [--effects] [--gallery]    a picture of the Add Asset (or Add Effect) window
lwe-editor ... --layer-menu-picture <png> --welcome-picture <png>   pictures of the Layers menu and the Welcome window
lwe-editor [folder] --smoke                                         the self check used by tools/check_editor.sh
```

`lwe-editor-tool` (`cmake --build build --target lwe-editor-tool`) makes the same files from the command line: `new`, `add-image`,
`add-puppet`, `add-effect`, `add-preset`, `add-solid`, `add-light`, `add-text`, `set`, `effects`, `presets`, `tex`, `mdl`, `pkg`,
`pkg-list`, `json`.

## Image editing, models and masks

- **Foreground Separation** (right click a layer > Image Editing): mark a few pixels of the foreground and background with the brush, the mask follows
  the colours; Mask tolerance, Quality level, Fill gaps and Smoothing tune it. OK replaces the layer's picture with the picture without the
  foreground and adds a layer with the foreground above it.
- **Texture channels** (Edit Puppet Warp > Texture channels): Add Channel takes a picture of exactly the layer's size; the pieces where it differs from the layer's picture are packed into an atlas and drawn over the layer with the weight you set (a constant; the clip holds it). Like Wallpaper Engine the engine only draws them for a layer that is rendered through a buffer, so a layer without effects gets the empty effect.
- **Character Sheet Creation** (Image Editing, layers without effects): build a hierarchy of limbs (Body at the root, Add Limb under the selected
  one), cut every limb out with the Foreground Separation window, and OK packs the limbs with a border into one sheet texture that replaces the layer.
- **Import Model** (Edit menu) takes a Wavefront .obj (and the .mtl and pictures next to it) and makes a 3D model layer with a light; in a 3D scene it writes what the original editor writes (the model keeps its size, no light). A .obj given to Create Wallpaper starts a 3D scene, and the new wallpaper window's template list has a **3D Scene** entry.
- **Effect masks**: effects with a mask (opacity, blend, tint, shake, water flow ...) list it in the Effects tab; double click it to paint (opacity
  and depth masks in grey, colour masks with a colour and an eye dropper, flow masks by dragging the way the water should flow).
- **Animated GIFs** added with Add > Image play as sprite sheets; the GIF template of the Template Wizard takes a GIF too.
- **User properties** whose `condition` is false are hidden in the User Properties pane while you change the others; changes of the definitions can be undone.
- **View > Language** starts the editor in another language the next time (the texts it shares with Wallpaper Engine come from its locale files).
- View > Show Debug > Puppet Mesh and Bones draws the mesh and skeleton of puppet layers, Light Cones the cone of every spot light.
- **Edit Puppet Warp** (the button of an image layer's Properties): click joints onto the picture to make a skeleton (click a joint to select it, the next click adds a joint under it), with a mesh from the picture's alpha, automatic weights and a sway wave; the chain is remembered, so the window can be opened again. Each joint's bone takes one of the original's physics presets (bouncy, gravity and drag) or an IK preset (Inverse kinematics arm/leg: the joint ends a chain of two parents; Rope with 4 elements; Inverse kinematics constrained): the editor then writes the chain sets and the target and pole controllers into the puppet like the original, and the weights window draws the chain bones grey. 3D perspective extrusion lifts the mesh by a depth painted per vertex (Paint depth: Raise, Lower, Flatten, Smooth, Smudge; the Extrusion scale is 0 to 2), the way the original's Geometry group does. While painting depth, Alt + drag turns the mesh (left or middle button) or slides it (right button) so it can be judged and smudged in 3D, Reset Camera puts it back, Show shading draws it lit with a wireframe of the chosen opacity.
- View > Layouts saves and restores the arrangement of the panes; Duplicate Texture (texture panel) gives a layer its own copy of a texture other layers share.
- File > Close Project, View > Show Axis, drag to reorder the elements of a particle, an Imported Files tab for scenes.

## Not done

Hand made bones and animations (the puppet template is a fixed two bone rig), a particle editor, sound editing, moving several layers in the viewport,
a timeline view with handles for animations, audio in the preview, and the engine drawing inside the window (the preview is a picture
of a separate headless engine process). Scripts, user properties and conditions are shown and edited as JSON.

## Checking it

`tools/check_editor.sh <lwe-editor> <lwe-editor-tool>` runs the self check offscreen (never on a real display); with
`LWE_ASSETS_DIR` set it also draws the preview, the live preview, an effect and a preset. `tools/check_editor_library.sh` opens real library wallpapers, exports them without edits and compares the engine's pictures (deterministic rendering). `tests "[editor]"` are the unit tests
of the library behind it.

`lwe-editor-tool material <assets folder> <shader> [COMBO=value ...]` prints what the material form offers for a shader (combos, textures, and the
constants the shader reads with those combo values); `lwe-editor-tool unused <folder>` lists the files nothing in a project refers to. The Add Asset
window's preset pictures are drawn by the engine the first time it opens (about 3 minutes for all of them, then cached).

## Apply Wallpaper, first start and installation

- **File > Apply Wallpaper** exports the open wallpaper into the editor's library folder (`~/.local/share/linux-wallpaperengine/editor-library/<title>`) and asks we_manager to show it on every screen (`we_manager --apply <folder>`). The folder is listed in we_manager as the library "Wallpaper Editor". Without we_manager the editor tells where the folder is.
- **First start**: the editor finds Wallpaper Engine's assets in your Steam libraries; when it can not, it asks for the folder (the `assets` folder of the Wallpaper Engine installation) and remembers it (Edit > Editor Settings changes it later).
- **Installing**: releases of the engine that include the editor carry `lwe-editor` next to `linux-wallpaperengine`; we_manager shows it under Settings (Wallpaper editor) and starts it with the engine and the assets already set up.
- Entries of the original editor that are not built yet are listed and greyed out with "(in progress)" (Character Sheet Creation, Edit Puppet Warp).

## The preview

The picture in the viewport is drawn by the engine itself, in a process of its own (headless, on the GPU), so an engine crash or a heavy scene never takes the editor down. The live preview (Run Preview) hands every frame the engine draws to the editor GPU to GPU: the engine exports a linear dma-buf per frame (`--screenshot-dmabuf-fd`, `src/WallpaperEngine/Render/FrameDmabufExporter.h`), the editor imports it as a texture of a `QOpenGLWidget` that sits under the viewport (`src/editor/PreviewGlWidget.cpp`), and the grid, guides and handles are drawn over it. Nothing is copied through the CPU: about 60 pictures a second at 1280 x 720 and a few percent of one core for the engine. When the editor cannot import dma-bufs (the offscreen platform, X11 with GLX, a driver without it) or the engine cannot export them, the frames come through a memory mapped mailbox (`--screenshot-mailbox`, `src/WallpaperEngine/Render/FrameMailbox.h`) and are drawn by the CPU, still at about 60 a second. `LWE_EDITOR_NO_DMABUF=1` forces that. A single picture (the preview after an edit) and the video export go through image files.

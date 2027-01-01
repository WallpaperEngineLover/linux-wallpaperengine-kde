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

- **Edit > Change Project Settings**: title, scheme colour, preview picture (capture the preview or import a file), the scene's resolution and the Workshop details (description, tags, violence, sexual content and content rating; a wallpaper needs a genre tag to be published). **View > Show Stats** draws the original's stats box (white, top right): the live preview's FPS, the texture memory of the project, the number of lights, expensive effects, and what the engine counted for the picture per frame (draw calls, primitives, shader programs, framebuffer copies, rendertarget changes). A row past its warning limit turns red, and *Automatically* shows only those rows. **Workshop > Workshop Rules** shows the rules (also once before the first *Share Wallpaper on Workshop*).
- **View > Show Debug**: *Show Particle Control Points*, *Show Hitboxes* and *Show Particle Collision* (on at first) draw their shapes over the viewport (collision spheres, planes, quads and the scene bounds of the particle layers). The *Low FPS Simulation* button of the toolbar holds the live preview to 22 frames a second (the original's value). Composition layers nest three deep at most.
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
  or a preview is added. Save as copies the project to a new folder (what was not saved yet goes into the copy only). *File > Export > Wallpaper Folder...* writes `project.json`, `scene.pkg` (or the video), a
  preview picture and the pictures its properties show, the same layout as a Workshop item or a backup (checked on library wallpapers: opened, exported without edits and
  rendered, the engine's picture is identical to the original's). *Scene Package (scene.pkg)...* in the same menu writes only the package. Unsaved changes are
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
- **Wallpaper details** (*Edit > Change Project Settings*; a video wallpaper has them in its panel): description, genre tags and content
  rating, written into `project.json`, which is what the Workshop publish dialog starts from.
- **Scene tree**: objects with their kind, a *Shown* checkbox, rename (F2), duplicate (Ctrl+D), delete, bring forward / send backward
  (Ctrl+Up / Ctrl+Down: later objects are drawn on top). Every change is one undo step (Ctrl+Z / Ctrl+Shift+Z).
- **Add**: image, puppet from an image (automatic mesh from the picture's alpha, a base and a tip bone and an optional looping sway),
  sound, solid layer, text, particle system, lights, an effect on the selected object (all 46 effects of the assets), a preset
  (74 variants: particles, rain, snow, fire, ...).
- **Properties**: the selected object's keys with typed editors (toggle, number, vector, colour, JSON); right click to add a common
  key or remove one. The *Effects* tab lists an effect's constants with their defaults and ranges, the *Scene options* tab
  the scene's `general` and `camera` values.
- **Viewport**: the picture the engine draws. Click picks the topmost object, drag moves it, a corner handle resizes it around its
  origin. A path is taken by its curve, a particle layer by the box around its living particles. Hold the button without moving to step through the layers behind it, Shift + click adds a layer to the selection, Ctrl + click takes it in or out.
  In a 3D scene the arrows, rings and boxes of the chosen tool move, turn and scale the layer; dragging beside them (or with the right button anywhere) looks around,
  the middle button rolls the view, and the wheel doubles or halves the flying speed while you look around.
  With the view focused W A S D or the arrow keys move it, in a 3D scene Q and E up and down; Shift is faster, Ctrl slower. The toolbar's frame box chooses how many frames the engine runs before the picture; View > Live preview (F6) keeps the
  engine running and follows its pictures (a few dozen per second), an edit restarts it.

## The window

The window follows the original editor's layout and look (dark skin, the icon font of your Wallpaper Engine installation, loaded at run
time and never shipped; without it the icons are plain text). A start with nothing to open shows the **Welcome** window: *Create
Wallpaper* (click it, or drop a picture, video or `.html` file on it or on the main window), the recent wallpapers, *Use a Template*
(a new scene and the Add Asset window), *View all Projects* and the documentation.

- **Layers**: a row per object with an icon for its kind; the eye and the red cross are on the selected row (an eye-slash stays on a hidden
  one). Drag a row to change the drawing order. Right click: *Center*, *Rotate CW / CCW*, *Copy / Paste Transforms*, *Lock* (saved with the scene as `locktransforms`; a click on the row's icon does the same),
  *Copy / Paste all Effects*, *Duplicate*. *Add Asset* and an effect's *Add* open the original's picker windows (Gallery / List, search, folding groups).
- **Several layers**: Ctrl / Shift click picks rows; Delete and the Nudge keys (Alt+arrows) act on all of them, the viewport moves, turns and scales them together about their middle, and Properties shows the rows they share (a dash where they differ; a new value goes to all of them, a locked layer keeps its transform), Ctrl+C / Ctrl+V copy and paste a layer inside the same wallpaper.
- **Scene options**: bloom, background and ambient colour, FOV, zoom, camera shake and parallax; everything else of `general` and `camera`
  is under *All settings*.
- **Properties**: the original's order for a layer (name, origin, angles, scale, blend mode, resolution, effects, tint, opacity, alignment,
  miscellaneous). A row's cog binds a user property, a timeline animation or a **script**, edits what is bound and takes it away again; the same menu is there for the settings of effects, an effect's visibility, animation layers, particle instances and scene options. The script window starts with the original's template; *Snippets* inserts event functions, script properties, module imports and ready made scripts; what a script draws with `editorDraw` shows in the preview; *Compile* checks the syntax
  with `node --check` when Node.js is there. A text layer has its words as a field, a particle layer an *Edit* button that opens its file.
- **Camera layers**: *Edit > Add Camera* makes a camera layer with its path file. Its Properties have *Edit Camera POV* (the button reads *Exit Camera POV* while it is on): then a left drag in the viewport moves the camera layer's origin (1.2 scene units per pixel, against the drag, one Undo step), and *Paths* lists the path file's paths with Add and Edit (the camera path window: eye, centre, up, zoom and field of view keys per frame). The preview is drawn through the camera while *Camera preview* is on (below).
- **Effects**: the box of a layer switches each effect on and off, *Edit* opens the list of all their settings: values, options and textures (a double click changes one, a right click binds it, a texture can follow a user property or the album cover). With *Enable Asset Creation* on, *New* in the Add Effect window makes an effect of your own that shows the picture unchanged, *Duplicate* copies the chosen effect under a name of your own; *Edit Shaders* in the effect's menu opens its shaders, *Snippets* there adds includes, uniforms, textures and options, *Apply* writes the file and draws the preview anew.
- **Animation layers** of a puppet: add, duplicate, remove, with visibility, additive, blend and playback rate. Each has a name, playback rate (0 to 2), blend and additive, and *Edit Animation* opens the puppet window.
- **Particle layers**: the *Particle System* block's Edit button opens the particle window (General, Renderers, Emitters, Initializers, Operators, Children, Control Points; the Add window lists the elements with the installation's names and descriptions; Apply and Close both keep the changes). *Layer Connections* connect an image layer to a *Layer image* emitter; the Opacity mask tile has *Paint*, which opens the brush window (Draw / Smooth, amount, size, opacity, hardness, show mask) and writes the mask as an 8 bit texture of the picture's size, or the folder button to pick a texture. Note: in the engine (and in Wallpaper Engine itself) a mask only takes effect when another layer has already loaded that texture. Under the picture: Show Stats, Show Axis, the background colour and Reset. *General > Material* edits the material of the particle.
- **Textures**: a texture of the Assets pane (an image icon) shows its picture, resolution, format and settings in the Properties pane; changing the format (R 8, RG 88, RGBA 8888, DXT5, DXT1), clamping, mipmaps or the point filter writes the texture again, *Export Texture File* saves the picture as a PNG and *Replace Texture* puts another picture in.
- **Bottom panes**: *Assets* (the project's folders; a material, particle system, model, picture (its model file) or sound can be dragged into the viewport, in a 3D scene it lands on the model under the cursor; a double click enters one, `..` goes back, a right click offers *New Material*, which writes `materials/<name>.json` with one `generic4` pass and opens the **material form** in the Properties pane: the shader, its options, textures with Browse (a picture becomes `materials/<name>.tex`), the constants the shader reads with those options and the render states (the blending modes that shader can draw, color write, depth test and write, culling, and shadow casting for the model shaders); it is read from the annotations of the shader files in Wallpaper Engine's assets, so it needs the assets folder; edits of a material, a texture or a path file are steps of Undo, and the files that come with an added layer, preset or effect are taken back with it), *Log* (clear, clear when the preview restarts, auto scroll) and *User Properties* (a scene's options for the wallpaper's property list: slider, checkbox, colour, combo box, text input, texture, shortcut, groups, titles, texts, pictures and dividers; *Edit Translations* holds their texts in every language Wallpaper Engine has, English is needed once there is a second one; each row has the control an end user gets, and moving it previews the value in the engine without saving it; a layer's value is bound to one through its cog menu). A particle layer's *Particle Instance* block (colour, opacity, playback rate, speed, size, count, lifetime, Reset) writes the layer's `instanceoverride`.
- **View**: mouse wheel zooms about the pointer, the middle button pans, *Reset Camera* comes back; *Preview Aspect Ratio* sets the shape
  of the desktop crop; grid, selection box, stats, desktop and phone crops are toolbar toggles.
  The grid marks the edge of a 2D scene and stripes what lies outside, in a 3D scene it is the floor with the three axes, which the layers cover; it is on at first. It never gets into the preview picture of the project.
- **File > Editor Settings** keeps *Enable autosaving* (on by default: a changed project with a folder is saved every minute) and the *Custom image editor path* (used by Edit with External Image Editor) next to the projects folder, the assets folder and the engine for the next start (an interactive start also
  looks for the assets in your Steam libraries); *File > Delete* removes a project of the workspace after asking.

## Publishing to the Steam Workshop

*Workshop > Share Wallpaper on Workshop* exports the project into `<workspace>/.publish/<title>` (the same folder every time, an item id
an upload wrote into its `project.json` is kept there, so publishing again updates the item) and starts we_manager with
`--publish <folder>`, which opens its publish dialog on it. Without we_manager on the PATH (`LWE_WE_MANAGER` names its program) the
dialog tells you where the folder is.

*File > Export > Wallpaper Folder...* writes exactly what the Workshop takes: `project.json`, the wallpaper (`scene.pkg`, or the video file), a
preview picture and the pictures its properties show, nothing else, all real copies (nothing shares storage with the project). we_manager's **Publish a wallpaper...**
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
  last picture runs into the first, and ffmpeg encodes them (the one of File > Editor Settings, the PATH, or the copy we_manager downloads). Which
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
lwe-editor [folder] --smoke                                         the self check used by tools/check_editor.sh (it changes and saves
                                                                    the project in the folder: give it a copy)
```

`lwe-editor-tool` (`cmake --build build --target lwe-editor-tool`) makes the same files from the command line: `new`, `add-image`,
`add-puppet`, `add-effect`, `add-preset`, `add-solid`, `add-light`, `add-text`, `set`, `effects`, `presets`, `tex`, `mdl`, `pkg`,
`pkg-list`, `json` and more (it lists them all when started without one). `new` and `new3d` refuse a folder that has a project.

## Image editing, models and masks

- **Foreground Separation** (right click a layer > Image Editing): with ONNX Runtime on the system it works like Wallpaper Engine 2.9: draw a
  bounding box around the object, add foreground and background prompt points, or paint marks with the brush or a polygon; SAM 2 (the model in
  the assets) cuts the object out and Mask tolerance, Fill gaps, Smoothing, Paint mask influence, Detail and Edge sensitivity tune the cut the way
  WE's helper does (`resourcecompiler64 -foregroundSeparation`; `tools/wecompare/probes/fgsep.py` compares both). OK replaces the layer's
  picture with the picture without the foreground, painted over by LaMa where the foreground was (or left transparent with Transparent
  background), and adds a layer with the foreground above it. Without ONNX Runtime the mask follows the colours of the painted marks (Mask
  tolerance, Quality level, Fill gaps and Smoothing).
- **Texture channels** (Edit Puppet Warp > Texture channels): Add Channel takes a picture of exactly the layer's size; the pieces where it differs from the layer's picture are packed into an atlas and drawn over the layer with the weight you set (a constant; the clip holds it). Like Wallpaper Engine the engine only draws them for a layer that is rendered through a buffer, so a layer without effects gets the empty effect.
- **Character Sheet Creation** (Image Editing, layers without effects): build a hierarchy of limbs (Body at the root, Add Limb under the selected
  one), cut every limb out with the Foreground Separation window (with the AI models in Puppet Sheet mode: Underlap amount, painted underlap,
  a Background limb is rebuilt behind its parent) and give it a pivot (Set Pivot, where the limb turns). OK packs the limbs into one sheet like
  Wallpaper Engine 2.9, writes its depth maps (with the models) and the sheet's metadata, and makes the layer a puppet: a root bone at the body
  and a bone at every pivot, moved back into place by the reference pose, background limbs drawn behind their parent, and with Smooth joint
  weights the limb's vertices near its joint lean on the parent bone. The weights are Wallpaper Engine 2.9's automatic weights with the sheet's
  island hints (every limb's piece of the mesh goes to its bone) and joint blends. A limb without a pivot moves with the limb above it. Character Sheet
  Creation on a sheet made this way opens its limbs again; OK then updates the sheet and the puppet in place, bones keep their animations and
  a locked mesh keeps the old layout; bones added to the puppet by hand stay and keep their weights, moved with their limb. Cutting a limb
  again opens it with its earlier cut, prompts and underlap.
- **Import Model** (Edit menu) takes a Wavefront .obj (and the .mtl and pictures next to it) and makes a 3D model layer with a light; in a 3D scene it writes what the original editor writes (no light; *Auto scale* brings a model that is far too big or too small to a size that fits the view, *Place in view* puts it where the view meets the ground, both are on at first). A .obj given to Create Wallpaper starts a 3D scene, and the new wallpaper window's template list has a **3D Scene** entry. *Configure Model* opens the Model Editor for a model imported from an animated .fbx or an .osmodel; of an .osmodel only the attachments and bone constraints can be edited, the rest is stored in the file.
- **Model Editor** (*Configure Model*): *General* has statistics, import settings and what the view shows (bounding box, hit boxes, capsules, normals and tangents), the other tabs the animations and their clips, state machines, attachments, events, bone constraints, blend layers and transitions. In the view, drag to look at the model from elsewhere, drag with the right button to turn the model in its lights, with Shift to move the picture; the wheel zooms, a click takes a bone or, on the *Attachments* tab, places the attachment on the surface.
- **Blend animations** (Model Editor, *State Machines*): the samples lie on a line (1D) or a plane (2D) over the range of their parameters. Drag a sample to move it, with Shift in steps of 0.25; drag anywhere else to change the values the preview plays with. The green ring is the timing master, a halo marks the samples mixed now. A new sample goes to a free place.
- **Path** (Add Asset): *Edit* in the Properties shows the points and handles over the preview, in 2D and 3D scenes. Click the curve to split it, click beside it to continue from the selected end, drag points and handles; in a 3D scene a point stays at its own depth. A layer that starts to follow a path keeps its place in the scene; a layer hung below a path follows it from its start. A layer cannot follow a path that hangs below it.
- **Effect masks**: effects with a mask (opacity, blend, tint, shake, water flow ...) list it in the Effects tab; double click it to paint (opacity
  and depth masks in grey, colour masks with a colour and an eye dropper, flow masks by dragging the way the water should flow). A new mask gets the size and
  format Wallpaper Engine gives it, one that is there keeps its own.
- **Animated GIFs** added with *Edit > Import Image* play as sprite sheets and can get a puppet (its mesh is cut from all frames together); the GIF template of the Template Wizard takes a GIF too.
- **User properties** whose `condition` is false are hidden in the User Properties pane while you change the others; changes of the definitions can be undone.
- **View > Language** starts the editor in another language the next time (the texts it shares with Wallpaper Engine come from its locale files).
- View > Show Debug > *Show Puppet Mesh and Bones* draws the mesh and skeleton of puppet layers, *Show Collision Capsules* the capsules of their bones, *Show Light Cones* the cone of every spot light. The entries are remembered.
- **Timelines**: *Edit Animation* opens a property's keys as a dope sheet (a row per channel) or as curves with handles: double click for a new key, drag to move, K for a key at the playhead, Del, Ctrl + C / V, the wheel zooms. *Animate path* in a path's panel puts all its points on one timeline of their own.
- **Global Timeline** (Wallpaper Engine 2.9, a tab at the bottom): one timeline for the whole scene. It lists the scene and every layer with all numbers, vectors and colours that can be animated, those of effects under *Effects* and of a puppet's clips under *Animations*; a layer below another one is listed below it. What has keys and the selected layers are unfolded, a value without keys is grey. Double click a value's row for its first key, which puts it on the timeline; when its last key is removed it is an ordinary value again. Values that follow a script or a user property are left out, the ones with a timeline of their own are marked *(Local)*: a right click changes the *Animation scope*. *Animate property* offers the values of the selected layer, its effects and the scene as a menu. With *Auto Key* on, a changed value becomes a key at the playhead.
- **Picture with Quick Effects** (*File > New*; needs the assets of Wallpaper Engine 2.9): a new scene from a picture with the chosen effects and their sliders. Depth parallax, heat haze and reactive fog need a depth map (white is near), water ripples a water mask, moving clouds the cut out sky; rain and snow land on the depth map when there is one. With ONNX Runtime on the system (an optional dependency, see the README) the maps are made from the picture with the models in the assets, as the original does; it is only looked up while running, without it depth map and water mask can still be given as pictures.
- A puppet follows its picture when that gets **another size** (*Replace* in the texture panel, the same image imported again, or a file changed outside once *Edit Puppet Warp* is confirmed), as in Wallpaper Engine 2.9: the old picture has to stay at the top left, mesh, bones and animations move along and the layer looks as before.
- **Import Puppet from PSD** (*Edit* menu), as in Wallpaper Engine 2.9: a character drawn in Photoshop (8 bit, RGB or grey) becomes a puppet layer. The document has one group called `Rig`; every group in it is a joint, groups inside are its child joints. A joint's painting is its layers or a group `Artwork`; a group `Appearances` holds drawings to switch between. A painted layer whose name starts with `joint` marks the joint, without one it goes where the painting meets its parent's. Masks, text, effects and blend modes have to be rasterized first. *Reimport PSD Puppet* puts a changed drawing into the same layer and keeps the physics, limits and appearance keys of its bones. *Image Editing > Reimport PSD Puppet* in the layer menu reads the changed PSD again, also for a puppet that Wallpaper Engine imported: painted weights and locked geometry move with their artwork.
- **Edit Puppet Warp** (the button of an image layer's Properties): click joints onto the picture to make a skeleton (click a joint to select it, the next click adds a joint under it), with a mesh from the picture's alpha (Mesh subdivision, Padding and Holes; a new puppet starts with 2, 7 and holes on like Wallpaper Engine's), automatic weights and a sway wave; the chain is remembered, so the window can be opened again. Each joint's bone takes one of the original's physics presets (bouncy, gravity and drag) or an IK preset (Inverse kinematics arm/leg: the joint ends a chain of two parents; Rope with 4 elements; Inverse kinematics constrained): the editor then writes the chain sets and the target and pole controllers into the puppet like the original, and the weights window draws the chain bones grey. 3D perspective extrusion lifts the mesh by a depth painted per vertex (Paint depth: Raise, Lower, Flatten, Smooth, Smudge; the Extrusion scale is 0 to 2), the way the original's Geometry group does. While painting depth, Alt + drag turns the mesh (left or middle button) or slides it (right button) so it can be judged and smudged in 3D, Reset Camera puts it back, Show shading draws it lit with a wireframe of the chosen opacity. Like Wallpaper Engine 2.9, turning on Cast shadow for a puppet layer with a genericimage4 material recompiles the puppet with virtual shadow geometry (each part of the mesh gets its own vertices and a height, so the shadow is not flat), turning it off takes that out again; both are one Undo step. *Appearances...* makes drawings a part of the puppet switches between (eyes, mouths, hands), as in Wallpaper Engine 2.9: put them next to each other on the picture with transparent space around them, click one and create a group, select the next and add it, drag it onto the faint reference. *Shared mesh* puts every drawing on the mesh of the group, *Separate meshes* gives each its own mesh and weights. The keys say which one the looping clip shows from which frame on.
- **Puppet geometry, blend shapes and clips** (*Edit Puppet Warp*): *Edit Topology...* locks the geometry, the mesh then no longer follows the picture. Vertices can be moved, vertices, edges and faces removed, faces drawn, edges opened (a mouth, an eyelid), *Reduce Vertices* and *Remove Inner Vertices* thin the mesh out; painted weights and depth stay where they were. *Unlock Geometry* goes back to the automatic mesh, without the blend shapes. With appearances the window warns when a mesh does not cover its drawing or reaches another one. *Blend Shapes and Expressions...*: a blend shape moves and fades vertices, can be opened to scripts and can fade with the distance to a bone; an expression is a number that mixes blend shapes. *Clips and Poses...* makes animations: every change to a joint (position, angle, scale, opacity) or an expression is a key at the shown frame, a pose can be saved and applied again at any frame. The layer plays the first of these clips. Blend shapes need the genericimage4 shader, a layer with genericimage2 is switched to it. *Open Marked Edges* opens a point only between two marked edges, an edge that ends at the border stays closed there. The eye next to an island hides it in the view only.
- View > Layouts saves and restores the arrangement of the panes; Duplicate Texture (texture panel) gives a layer its own copy of a texture other layers share.
- File > Close Project, View > Show Axis, drag to reorder the elements of a particle, an Imported Files tab for scenes.

## Not done

Audio in the preview, and the engine drawing inside the window (the preview is a picture of a separate headless engine process).

## Checking it

`tools/check_editor.sh <lwe-editor> <lwe-editor-tool>` runs the self check offscreen (never on a real display); with
`LWE_ASSETS_DIR` set it also draws the preview, the live preview, an effect and a preset. `tools/check_editor_library.sh` opens real library wallpapers, exports them without edits and compares the engine's pictures (deterministic rendering). `tests "[editor]"` are the unit tests
of the library behind it.

`lwe-editor-tool fgsep <assets folder> <request.json> <foreground.png> <background.png>` runs the Foreground Separation on a request in the
form WE's editor sends its helper (src, mask, points, the bounding box, the settings, inpaintBackground).
`lwe-editor-tool panels` prints the values the property panels show for keys a file leaves out, in 2D and 3D scenes.
`lwe-editor-tool quickeffects <assets folder> [<picture> <out folder> <effect,...> [--depth <picture>] [--water <picture>]]` lists the quick effects or makes the project.
`lwe-editor-tool material <assets folder> <shader> [COMBO=value ...]` prints what the material form offers for a shader (combos, textures, and the
constants the shader reads with those combo values); `lwe-editor-tool unused <folder>` lists the files nothing in a project refers to. The Add Asset
window's preset pictures are drawn by the engine the first time it opens (about 3 minutes for all of them, then cached).

## Apply Wallpaper, first start and installation

- **File > Apply Wallpaper** exports the open wallpaper into the editor's library folder (`~/.local/share/linux-wallpaperengine/editor-library/<title>`) and asks we_manager to show it on every screen (`we_manager --apply <folder>`). The folder is listed in we_manager as the library "Wallpaper Editor". Without we_manager the editor tells where the folder is.
- **First start**: the editor finds Wallpaper Engine's assets in your Steam libraries; when it can not, it asks for the folder (the `assets` folder of the Wallpaper Engine installation) and remembers it (Edit > Editor Settings changes it later).
- **Installing**: releases of the engine that include the editor carry `lwe-editor` next to `linux-wallpaperengine`; we_manager shows it under Settings (Wallpaper editor) and starts it with the engine and the assets already set up.

## The preview

The picture in the viewport is drawn by the engine itself, in a process of its own (headless, on the GPU), so an engine crash or a heavy scene never takes the editor down. The live preview (Run Preview) hands every frame the engine draws to the editor GPU to GPU: the engine exports a linear dma-buf per frame (`--screenshot-dmabuf-fd`, `src/WallpaperEngine/Render/FrameDmabufExporter.h`), the editor imports it as a texture of a `QOpenGLWidget` that sits under the viewport (`src/editor/PreviewGlWidget.cpp`), and the grid, guides and handles are drawn over it. Nothing is copied through the CPU: about 60 pictures a second at 1280 x 720 and a few percent of one core for the engine. When the editor cannot import dma-bufs (the offscreen platform, X11 with GLX, a driver without it) or the engine cannot export them, the frames come through a memory mapped mailbox (`--screenshot-mailbox`, `src/WallpaperEngine/Render/FrameMailbox.h`) and are drawn by the CPU, still at about 60 a second. `LWE_EDITOR_NO_DMABUF=1` forces that. A single picture (the preview after an edit) and the video export go through image files.

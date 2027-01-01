# wecompare - library inventory and comparison against the real Wallpaper Engine

Tools to scan a workshop library for features, render every wallpaper with this engine and with the real
Wallpaper Engine (2.8.x, Windows build under Wine + DXVK on an isolated display), and compare the two.

Data locations (all overridable):

| what | default | env |
|---|---|---|
| workshop items | `/workspace/SteamLibrary/steamapps/workshop/content/431960` | `LWE_WORKSHOP_DIR` |
| WE assets | `/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets` | `LWE_ASSETS_DIR` |
| feature database, results | `~/.local/share/lwe-library` | `LWE_LIBRARY_DIR` |
| Wine prefix + WE install copy | `~/.local/share/we_live` | `WE_LIVE_DIR` |
| WE reference frames | `~/.local/share/we_live/refs/<id>/f*.png` | `REFS` |

## Scripts

- `scan.py [ids]` - feature scan (reads scene.pkg in memory, well under a second for 100+ items). Writes
  `features.json` and `FEATURES.md` (feature -> item ids, rarest first) and prints new/removed items.
- `render_we.py [ids | scene paths]` - real WE reference frames, ~12s per item (~30s for 100+ object scenes):
  a fresh WE per item that is captured as soon as the first frame is rendered instead of after fixed sleeps.
  Skips items that already have frames unless `FORCE=1`. Scene dirs/files (test variants) go to
  `$REFS/<dir name>`. `FRAMES`, `INTERVAL`, `SETTLE`, `SWITCH_TIMEOUT` (per attempt), `RETRIES` (new instances while the window stays flat, video-texture scenes need that sometimes) tune the capture. Reusing one
  instance via `-control openWallpaper` doesn't work under Wine (the command only re-shows the UI window).
- `render_ours.sh <outdir> [ids]` - headless GPU render of this engine at the WE window size (1920x1058), cursor at WE's pointer position,
  frame 600 at 30 fps. `LWE=<dir>` picks another build (the dir needs its own copy of the lib .so).
- `compare.py <ours dir> <review dir> [ids]` - scores against the closest WE frame (they animate), writes
  `<id>.png` (WE | ours, diff heat below), 4-item `sheet_*.png` for skimming and `scores.json`
  (mean diff, area with big differences, WE frame-to-frame motion, global shift by phase correlation).
- `frames.py <id> <ours.png> <out.png>` - all WE frames plus ours in one grid, to tell animation from real
  differences.
- `crop.py <id> <ours.png> <out.png> x y w h [zoom]` - same region of both side by side.

`probes/` has the scene generators and readers of the behaviour checks against live WE (2026-11-11). Each `make`s a scene (or
a set), you render it with `render_we.py` (live WE) and `render_ours.sh` (`LWE_WORKSHOP_DIR=<root>`), and `read` prints what the
picture shows, so the two outputs can be diffed:

- `vector_string.py` - what a script's string (or Vec of another size) does to a vector property (`color`, `scale`, `origin`,
  `size`): one scene per case, 26 returns per property.
- `user_texture_cover.py` - how a user texture fits its layer, solid layer and ordinary image object of an `"instanced": true`
  model, wide/tall/square test images made of coded cells. WE only loads user files through a workshop style preset
  (`<root>/9000012` depends on `<root>/9000011`, which needs a `scene.pkg`) and the property type is `scenetexture`.
- `gif_decoder.py` - GIF user textures (a `scenetexture` preset per case, 16x12 GIFs written byte by byte: disposal, transparency,
  interlace, a frame past the canvas, code widths); `read` prints the distinct canvases in order. Live WE 2.9.74 and this engine agree.
- `material_constants.py` - constants of an image object's own material with an animation or script (grab several frames).
- `text_enum_fallback.py` - horizontalalign / verticalalign strings WE does not know (table lookup, first entry wins: left and center); `make <dir>`, render with `render_we.py` and `render_ours.sh`/`headless_render.sh`, `read <png>` prints where each text sits.
- `shader_if_expressions.py` - 53 `#if` / `#elif` expressions in one scene (undefined identifiers, `defined`, `%`, ternary, shifts, bit operators, hex, float literals, division by zero, macro recursion, comments, suffixes): green where the branch is taken, red where not, black where the shader failed to build. WE under Wine and this engine give the same answer on all of them (the first 20 also on the Windows VM) since the engine evaluates `#if` itself (`Render/Shaders/ConditionalDirectives.cpp`).
- `resolution_scale.py` - generator for a static scene (four effect tiles on a high detail texture) for WE's resolution setting; `compare` prints how far each engine's reduced frame is from its own full one. The blur and blur_precise tiles did not render in WE under Wine, so the check was made on library scenes instead: set `general.user.resolution` of both users in `we28/config.json` to `quarter`/`half`, run `render_we.py <ids>` (FORCE=1), render this engine with `--resolution`, and compare the Laplacian energy of the frames (quarter over full agreed to three digits on three scenes).
- `pointer_state.py` - a shader that shows `g_PointerPosition` and `g_PointerState` as colours; `plan we|ours free|held` prints the pointer plan for `wine/we_cursor.sh` and for `LWE_HEADLESS_CURSOR_PATH` (time 0 so the short headless render sees it); same values in both.
- `systemfonts.py` - one text per `systemfont_*` family; `read <png>` prints each ink box and its width relative to the first. Capture WE with `winvm/scene_shot.sh` (real Windows fonts) and this engine with `headless_render.sh`: Wine has no Windows fonts.
- `api_cases.py` - generic script API probe: each group (`api_cases.py list`) is a list of JS expressions run in order in the third update, one text line per case; `make <dir> <group>` (or `<group>_<n>` for one case). Groups cover the scene/layer/effect/engine/input API, `createScriptProperties`, `localStorage`, value coercions, scene settings (`sceneset`), light and group values (`layervalues`) and the script JavaScript environment (`jsenv1`-`jsenv12`: globals, ICU-less locale methods, V8 14.7 built-ins, base64/hex, `fuzz1`/`fuzz2`: hashes of about 125 built-in behaviours, `modules1`: WEMath/WEColor imports). Render with `render_we.py <dir>` and `render_ours.sh` (a private `LWE_WORKSHOP_DIR` root holding the scene dirs, `JOBS=1`), then `line_pairs.py <we frame> <ours png> <prefix> [lines] [--stacks]` stacks the text lines of both pictures. A regex literal with `\p{}` kills a whole probe script in WE (early error), build such cases with `new RegExp` in a try.
- `voronoi/` - the glass shatter transition's `CreateVoronoiFacets` of the original (`cloneextensions64.dll`) as an oracle: `voronoi_oracle.c` (built with `python3 -m ziglang cc -target x86_64-windows-gnu`, run under Wine, bounds -1 -1 1 1) and `make_cases.py <out dir> [count] [first seed]` (CRT `rand()` site sets as the transition draws them, one answer file each); `LWE_VORONOI_DIR=<out dir> tests "[.realvoronoi]"` compares the cells, their corner order and the facet order. Same corners, corner order, first corner and facet order on 100 sets.
- `size_assign.py` - does `layer.size = Vec2` change the drawn size (`make <dir> [--image]`, `read <png> [--we]`): no, in both engines (from 2.9 on the write throws, `size` is read only).
- `microtask_order.py` - promise reaction, async function and timer order after the third update, and what a property script that returns a promise or thenable does: identical in both.
- `preset_layers.py` + `ours_presets.sh` - the `general.wpresets` format and how a user preset layers over a workshop preset:
  `preset_layers.py config` adds the saved presets to the rig's config.json (back it up and put it back), WE is started with
  `WE_EXTRA_ARGS="-preset <name>" render_we.py <root>/9000002/project.json`, this engine gets a private Steam tree with one
  playlist per case.

`wine/` has the lower level real-WE helpers:

- `we_led.sh <scene dir> <out dir>`, `we_patch_led.py`, `gdb_force_led.py`, `led_scenes.py`, `cuestub/` - WE's LED plugin under Wine: a stub of the
  Corsair SDK (`cuestub/build.sh`) with an 80 x 10 "probe" keyboard records the frame WE hands the plugin (`/tmp/lwe-cuestub/probe_<n>.ppm`). The plugin
  only loads when WE's UI starts it, so `we_patch_led.py` patches the rig's copy of `wallpaper64.exe` (`.orig` kept) and `gdb_force_led.py` switches the controller on.
  `led_scenes.py` writes six scenes with `ledsource` on different layers; ours goes through `tools/check_leds.sh` and `tools/openrgb_probe.py`.
- `we_display.sh` - starts the isolated display :98 (headless weston + Xwayland in a private runtime dir).
- `ours_window.sh <scene dir> <seconds> [engine args]` - this engine as a 1920x1080 window on :98, isolated like
  WE, for timing grabs off the same X server as live WE. Sets `vblank_mode=0`: Xwayland on the headless weston
  presents a vsynced GLX window at 1 Hz. Its first present takes ~0.7 s there (20 ms headless), so the first frame
  is late.
- `we_full.sh <scene> <outdir> [count] [interval]` - single cold run with full-screen grabs.
  `WE_DESKTOP=1` runs WE in desktop mode (wallpaper of monitor 0, fullscreen, no window frame) instead of
  `-playInWindow`: Wine has no Progman/WorkerW shell windows, `wedesktop.c` (built on first use with
  `x86_64-w64-mingw32-gcc`, or `python3 -m ziglang cc` when that is missing) provides the Windows 10 layout WE looks
  for. `WE_UNLOAD=1` opens another wallpaper (`WE_UNLOAD_SCENE`) before stopping, so WE unloads the scene and writes
  its script localStorage to `bin/scenestorage`; give it a `WE_LIVE_DIR` whose `we28/bin` is a real folder of links,
  not a link into the Steam install. `WE_WAIT=<seconds>` (default 25) is the wait before the first grab.
- `span_display.sh start <WxH+X+Y>... | layout ... | stop | env` - a private multi monitor display: headless sway with
  one output per argument at that position (60 Hz) and its own Xwayland as window manager, so Wine sees one RandR
  monitor per output. sway runs under proot with a private `/tmp` (the shared X socket directory is read-only, and
  lock files for :0-:9 keep it off the desktop's display number); everything lives in `$WE_SPAN_DIR`
  (`~/.local/share/we_live/span`), which also holds a WE install copy and a Wine prefix with `"Managed"="N"` (WE's
  windows land where WE puts them).
- `we_span.sh <scene> <outdir> [count] [interval]` - live WE in desktop mode on those monitors (`WE_SPAN_MONITORS`),
  `WE_SPAN_LAYOUT` 0/1/2 = per monitor / stretch over all / clone, `WE_SPAN_GROUP="Monitor0,Monitor1"` a stretch group,
  `WE_SPAN_CURSOR` pointer positions (XTest warps, Wine reads the X pointer); grim grabs of the whole layout. It
  writes `wallpaperconfig` and starts WE without `-control` (openWallpaper rewrites the config without the layout),
  and turns `safemode` off: a killed WE leaves `faultyShutdown` set and the next start would run `-nowallpapers`.
- `we_pause.sh <scene> <outdir> [seconds]` / `ours_pause.py <scene> <outdir>` - a global pause and resume (6 s and 12 s) under live WE
  (desktop mode, `-control pause`; `-playInWindow` ignores it) and under this engine (mocked UPower battery with
  `--fps-battery 0`), frame numbers of the videotex kit's `scene_pause` decoded into `frames.txt`
- `ours_span.sh <scene> <outdir> [count] [interval] [engine args]` - this engine on the same outputs
  (`OURS_SPAN_SCREENS` = the `--screen-span` list, `none` for one `--screen-root` per output), pointer through a wlr
  virtual pointer. `../spancmp.py <we dir> <ours dir> [WxH+X+Y...]` compares the grabs per output.
- `we_resize.sh <scene> <outdir> <WxH>...` / `ours_resize.sh` - `-playInWindow` (ours: `--window` on the same
  Xwayland) started at the first size and resized to the others: WE through `wewinsize.exe` (SetWindowPos inside
  Wine, WE's own WM_SIZE path), ours by an X configure. `WE_RESIZE_FRESH`/`OURS_RESIZE_FRESH` start fresh per size,
  `RESIZE_POINTER="dx,dy"` puts the pointer at the same client position in both.
- `we_cursor.sh <scene> <outdir> "x,y x,y" [settle]` - warps the pointer before each grab (parallax, cursor).
- `we_capture.sh <scene> [secs]` - RenderDoc capture of one WE frame (inspect with `tools/rdc_dump.py` on :98,
  `rdscripts/` has the replay scripts).
- `audio_sink.sh start|stop|env|record <wav> <secs>` - a private PulseAudio (or, where pulseaudio isn't installed, a private PipeWire + pipewire-pulse + WirePlumber) with one null sink (never the desktop's
  server) and a recorder on its monitor. `WE_AUDIO_REC=<wav> we_full.sh ...` plays live WE into it, and
  `HEADLESS_RENDER_PULSE_SERVER` does the same for `tools/headless_render.sh`; `../wavstat.py` prints levels. Align
  recordings by onset, not wall clock. `headless_render.sh` refuses a private server that is also the caller's
  `PULSE_SERVER`, so run it with `env -u PULSE_SERVER`. `WE_HRTF=1 we_full.sh ...` puts WE's sound objects on the
  headphones (HRTF) path: an `alsoft.ini` with `stereo-mode = headphones` next to `wallpaper64.exe`, which OpenAL Soft
  1.21.1 reads from the exe's folder; without the variable the file is removed again. Compare with this engine's
  `--hrtf on`. A sink left as the private server's default by another test (e.g. one with a headphone form factor)
  takes WE's audio away from `lwe_null`: `pactl set-default-sink lwe_null` first.
- `WE_PULSE_SERVER=unix:<socket> WE_PULSE_COOKIE=<file>` (`audio_sink.sh env` prints both) lets `render_we.py` capture a private sink's monitor for the spectrum, so a tone played into the sink drives audio reactive layers.
- `WE_WINE_DIR=<wine build root> WE_PREFIX=<prefix>` run WE on another Wine (e.g. WineHQ 11.0 unpacked into
  `~/.local/share/wine11`, prefix `~/.local/share/we_live/wineprefix11` with upstream DXVK 3.1.1 PE DLLs and
  mscoree/mshtml disabled), `WE_WINEDEBUG` sets WINEDEBUG.
- `gdb_video_hr.py` - HRESULTs of WE's video texture upload (keyed mutex + TransferVideoFrame) on a live WE.
- `gdb_video_state.py` - the video player's play gate (play requested, last bind vs scene frame counter), the
  OnVideoStreamTick result and each texture bind / TransferVideoFrame call, logged when they change.
- `gdb_video_texdesc.py` - the video texture's `D3D11_TEXTURE2D_DESC` and the shared handle the player opens; attach
  before the wallpaper loads (WE loads in about a second).
- `sharedvideo/run.sh <video> [seconds]` - builds and runs `sharedvideo.exe`, WE's video texture path rebuilt as a
  small D3D11 program (keyed-mutex texture shared between a render and a player device, media engine
  TransferVideoFrame, readbacks on both sides; `SV_WE=1` WE's byte stream load, `SV_THREAD=1` its tick/transfer
  thread split, `SV_RFLAGS`/`SV_FORMAT` device flags and texture format). `sharedvideo.exe --open <handle>` reads a
  live WE's video texture from a second process in the same prefix. Needs the MinGW compiler: Fedora's mingw64-gcc,
  -gcc-c++, -headers, -binutils and -cpp rpms unpacked into `~/.local/share/mingw-root` (`dnf download`, `rpm2cpio`,
  no root), `MINGW_CXX` overrides.
- Video textures under Wine 11.0 stop after one pass: `SetLoop` is a stub, the ENDED event makes WE drop play and
  Wine's fallback transfer then clears the texture to transparent black. Test with a video longer than the capture.
- `repack_pkg.py in.pkg out.pkg name=file ...` - replaces files inside a scene.pkg (test variants of scenes
  whose texture names Wine can't open in folder mode).

## Proton

`wine/proton.sh` installs Proton builds next to the system Wine and gives every WE script a third backend:
`WE_PROTON=<name>` on `render_we.py` (frames go to `$WE_LIVE_DIR/refs_proton/<name>`), `we_full.sh`, `we_cursor.sh`,
`we_capture.sh`, `we_resize.sh`, `we_span.sh` and `sharedvideo/run.sh`; `eval "$(wine/proton.sh env <name>)"` sets
`WE_WINE_DIR`/`WE_PREFIX` for anything else (e.g. the `videotex` kit's `we_video.sh`).

    wine/proton.sh available                       # GE-Proton and proton-cachyos releases, Valve branches
    wine/proton.sh install GE-Proton11-9           # GitHub tarball, sha512 checked, into ~/.local/share/proton
    wine/proton.sh install proton-experimental     # Valve, from Steam's CDN
    WE_PROTON=GE-Proton11-9 ./render_we.py 1367456719

- The shim (`$PROTON_DIR/<name>/shim/bin/wine`) runs Proton's own `run` path through `proton_run.py`, which only
  swaps the last step (starting the program through steam.exe) for a plain `wine <program>`. `runinprefix` is not
  enough: Proton adds its DXVK/vkd3d-proton dll overrides in the prefix setup that only `run` does, so WE silently
  ran on wined3d. Valve's steam.exe also asserts without a Steam client. Each prefix is
  `$WE_LIVE_DIR/proton/<name>/pfx`, `SteamAppId` is 431960, xalia is off. Check `wallpaper64_d3d11.log` in
  `$WE_LIVE_DIR` for the DXVK version Proton brought (GE 11-9: 3.1.1-75).
- No Steam Linux Runtime container: pressure-vessel needs user namespaces, which Docker doesn't give, so Proton runs on
  the image's libraries (the Mesa/RADV a Steam user's container imports anyway). Proton's wine starts every program
  through the i386 preloader, so the image needs `glibc.i686` and the 32-bit libraries in the Dockerfile; without them
  `wine/proton.sh i686` unpacks a private glibc and the shim runs Proton under proot (slower, no timing work).
- Valve builds come from Steam with DepotDownloader (`wine/proton_valve.sh`, tools in `~/.local/share/proton/tools`).
  Anonymous logins only get Proton Experimental, `STEAM_USER=<account>` the numbered branches (asks for the password
  and Steam Guard code, run it in a terminal). DepotDownloader writes symlinks as empty files and leaves their targets
  encrypted, `steam_manifest_links.py` restores them (1896 in Experimental) with the depot key, plus the executable bits
  and `steampipe_fixups.json`. steamcmd refuses anonymous Proton downloads ("No subscription").

Compared with system Wine 11.0 + DXVK 3.1.1 (2026-10-15, GE-Proton11-9, proton-cachyos 11.0-20261005, Valve
experimental-11.0-20261008):

| case | Wine 11.0 | GE | CachyOS | Valve experimental |
|---|---|---|---|---|
| scenes (1111948150, 2488408736) | ok | same frames | same | same |
| `systemfont_*` texts (2431040693's clock) | not drawn | drawn | drawn | drawn |
| video wallpaper (1367456719) | black | plays | black | Proton's color bar placeholder |
| video textures in scenes (`tests/videotex`) | one pass, then cleared | WE crashes | WE crashes | WE crashes |
| web wallpapers | white page | Chromium browser window | same | same |

Video textures: under every Proton build the source resolver hands WE's wrapper media source a null inner source
("Unimplemented flags 0x11", Valve: "Unsupported demuxer"), and WE dereferences it in
`CreatePresentationDescriptor` (`sub_1400F1780`, crash at `wallpaper64.exe+0xF178D`); `PROTON_MEDIA_FORCE_GST=1`
(CachyOS) doesn't change it. `media_engine_SetLoop` is a stub in all of them too, so the loop seam still needs the
Windows VM. So: GE-Proton for video wallpapers and texts with system fonts, plain Wine for video textures.

## Windows VM (`winvm/`)

For what only real Windows shows (Media Foundation's video loop, anything Wine emulates instead of running). Needs
`/dev/kvm` in the container (`docker-compose.yml` passes it, `KVM_GID` is the host's kvm group) and QEMU, OVMF, swtpm,
xorriso and smbd (Dockerfile). Everything lives in `~/.local/share/winvm` (the `wine-we` volume): disk, TPM state,
firmware variables, the ISO, and `share/`, which Windows sees as `\\10.0.2.4\qemu`.

- Windows 11 IoT Enterprise LTSC evaluation ISO from Microsoft's Evaluation Center into `iso/`, then
  `winvm.sh install` (unattended, `autounattend.xml`: local account `we`/`we`, auto logon, `firstlogon.ps1` turns off
  sleep, lock screen, UAC and updates). The OOBE region/keyboard pages may still need `winvm.sh keys ret` three times.
- The evaluation has to be activated online once or it reports "expired" and shuts down every hour:
  `WINVM_RESTRICT=off winvm.sh start`, `winvm.sh run -c 'cscript //nologo C:\Windows\System32\slmgr.vbs /ato'`, then
  boot it offline again (90 days). Otherwise the network is `restrict=on`: nothing but the SMB share.
- After 42 days the account's password expires and the VM stops at the login screen (the agent never starts, `winvm.sh run`
  times out): click the password box (`qmp.py <sock> pointer 620 460 1280 800`, `click left`), `type we`, `keys ret`, OK, enter `we`
  as the new password twice (Windows accepts the same one), OK, then
  `winvm.sh run -c 'net accounts /maxpwage:unlimited; Set-LocalUser -Name we -PasswordNeverExpires $true'`.
- `winvm.sh bootstrap` once: types the agent installer into Win+R. The agent (`agent.ps1`, a logon task) runs every
  script `winvm.sh run <file.ps1 | -c '...'>` drops into the share and returns its output. GUI programs go through
  `winvm.sh launch <exe> [args]` (a one-off scheduled task; a program started from a job inherits its output handles
  and the agent would wait for it).
- `winvm.sh shot <png>` / `keys` / `type` go through QMP, the display is never on a real one. No audio device.
- Live WE: copy `we_live/we28` dereferenced into `share/` and on to `C:\winvm\we28` (robocopy), start it with
  `launch 'C:\winvm\we28\wallpaper64.exe' '-control openWallpaper -file <scene.json> -monitor 0 -playInWindow -silent'`,
  then `run we_window.ps1` hides the "Wallpaper UI" pop-up (it covers the middle of the window) and prints the client
  rectangle. D3D11 is WARP (Microsoft Basic Display Adapter, feature level 12_1), so heavy scenes are slow.
- `winvm/scene_shot.sh <scene dir> <out.png> [wait s]` (one agent job per step with a timeout: a stuck agent job blocks every later `winvm.sh run` for up to 10 minutes, then `winvm.sh kill && winvm.sh start`, wait about 90 s for the agent) runs one scene (a loose folder with project.json and scene.json, e.g. a probe's `make` output) on the VM's WE and saves the window's client area; checked 2026-11-12 with `probes/text_enum_fallback.py` and `shader_if_expressions.py`: real Windows gives the same answers as WE under Wine (text enum fallbacks, all 20 `#if` cases). The window is about 1284x781 (the VM screen is 1280x800), the taskbar covers its bottom edge, so read probes by fractions of the scene and keep the layout in the upper part.
- `grab_frames.py <qmp.sock> <out> <seconds> <x y w h>` decodes the `videotex` kit's frame number from screendumps (~85
  per second), `../videoseam.py` turns such grabs (or `grab_ours.py`'s) into loop seam statistics.
- `sharedvideo.exe` (built by `wine/sharedvideo/run.sh`'s compiler line) never sees the media engine load on WARP,
  WE itself plays fine there.

## Regression pass after engine changes

    ./render_ours.sh /tmp/ours [ids] && ./compare.py /tmp/ours /tmp/review [ids]

WE refs only need re-rendering when the item was updated on the workshop (`mtime` in features.json). Pick
targets by feature from `FEATURES.md`.

## Setting up the WE side (once per `WE_LIVE_DIR`)

    mkdir -p $WE_LIVE_DIR/we28 && cd $WE_LIVE_DIR/we28
    cp <wallpaper_engine>/distribution/wallpaper64.exe <wallpaper_engine>/distribution/version.json .
    ln -s <wallpaper_engine>/distribution/bin bin; ln -s <wallpaper_engine>/assets assets
    ln -s <wallpaper_engine>/distribution/plugins plugins
    # the same once more as $WE_LIVE_DIR/we29 from a 2.9 install: wine/we_compile.sh and the compile_* probes take it from there
    bash wine/we_display.sh
    WINEPREFIX=$WE_LIVE_DIR/wineprefix DISPLAY=:98 wine wineboot --init
    # DXVK dlls into the prefix (Debian: `dxvk-setup install -s -y`); copy, never symlink, WE_WINED3D=1 needs wined3d
    for d in d3d11 dxgi; do
        cp /usr/lib64/wine-wow64/wine/x86_64-windows/dxvk-$d.dll $WE_LIVE_DIR/wineprefix/drive_c/windows/system32/$d.dll
    done

For RenderDoc: `mkdir -p $WE_LIVE_DIR/vklayer; cp wine/renderdoc_capture.json $WE_LIVE_DIR/vklayer/;
cp wine/rd_trigger.py $WE_LIVE_DIR/`, and `cp wine/qrenderdoc_analytics.json ~/.local/share/qrenderdoc/analytics.json`
(the first-run analytics dialog blocks the trigger script otherwise). Set `"postprocessing": "enabled"` in
`we28/config.json` (WE's default; disabled turns bloom off and shows up as false differences).

## Pitfalls

- Audio: if the desktop's audio server socket is reachable (e.g. a shared `/run/user/<uid>/pulse`), Wine and
  this engine both connect to it. WE then plays wallpaper sounds on real speakers and both sides pick up real
  system audio, so audio-reactive layers differ between runs. All scripts point `PULSE_SERVER` /
  `PIPEWIRE_REMOTE` at dead sockets; keep that in anything new (verify with `strace -f -e trace=connect`).
- Never use :0 for WE. DXVK crashes on Xvfb (0 Hz mode), hence weston + Xwayland on :98.
- Scores are only a triage hint: scroll/shake/particles, wall-clock texts and heavily downscaled 8K scenes score
  high while matching. Check `frames.py` before calling something different.
- Web wallpapers can't be compared (WE's CEF under Wine renders a white page, this engine renders black
  headless). The video wallpaper type is black in WE under Wine (video textures inside scenes do play), use
  `WE_PROTON=GE-Proton11-9` (see Proton) or the Windows VM.
- Texts using `systemfont_*` aren't drawn by WE under Wine (the prefix has no Windows fonts); Proton prefixes have
  its font set and draw them.
- Folder scenes with CJK texture names fail to load textures in WE under Wine: pass scene.pkg (or repack).
- Crop: WE window = `[30:1080, 4:1920]` of the :98 screen, ours `[0:1050, 0:1916]`.

- `phase_scan.py <out> [ids]` - scores ours at many time offsets (fixed timestep, frames 15..600) against every WE frame of an item and
  keeps the best pair: an item that is the same in both engines reaches the noise floor at some offset, one that stays above ~5
  differs. `--swap-rb-video` also tries the WE frames of video texture items with red and blue exchanged, live WE under Wine draws some of those with
  R and B exchanged (the mp4 of 3818199837 is blue, WE showed orange, ours matches the file; with the swap seven such items score 3 to 5).
  Capture WE and ours within minutes of each other for scenes that follow the clock.

  Both engines have to run the same settings: the rig's WE config has `msaa` x2 (`we28/config.json`), so ours needs `--msaa x2`
  (`phase_scan.py`, `align_scan.py` and `render_ours.sh` pass it: `alphatocoverage` materials such as 2924081598's beanstalk come out
  black without it) and WE's pointer position (`LWE_HEADLESS_CURSOR=0.49792,0.51796`). A scene that changes fast (WE frames one second apart
  differing by 45) needs offsets a frame apart, not half a second: align with a coarse scan and then refine around the minimum
  (2924081598: frame 126 of the 1/30 s timeline = WE's first capture, 6.3 at 125 and 127 neighbours 15-16, 0.5-1.4 with x2).
  Compare with `--allow-parallax-overflow` too (the scan tools and `render_ours.sh` pass it): ours clamps a parallax displacement
  to the image's own size by default, WE does not, so a layer smaller than the screen sits a few pixels off (3468152877's `八重樱1`:
  3.6 px, then the whole item 5.6 -> 1.7). Its y offset still differs by 1.8 px for that layer, unexplained.

- `strip_variants.py <id> [out]` - four stripped scene folders of a scene wallpaper (`base` image layers only, `fx` with the layers' effects, `fxp`
  with the particle systems, `full` as shipped); capture each with `render_we.py <folder>` and score it with `align_scan.py <folder>`: the step
  where the difference shows up names the kind of layer. 2026-11-06, ten items that scored 6-17 in the plain comparison: `base` and `fx` matched
  WE at 0.0-1.3 in nine, the whole remainder came in with the particle systems (random, compare their contribution statistically: system
  `full - fx`, ours/WE 0.84-1.05; two Dock items looked 1.3-2 on one WE launch and sit inside WE's own spread over four launches) and the
  clock text. 3621923790: puppets alone 0.04-0.08, butterflies alone 0.5-1.3; together 2.9 because WE starts each layer's animation
  clock when that layer loads (3 frames apart here), ours starts them together.
  A script that animates from `Date.now()` (3453730450's camera zoom-in over 10 s) cannot be compared with fixed timestep renders: the
  renders take far less real time than the scene time they simulate, so the camera is still far away (small moon, 13.8 at the base
  step). Render ours in real time instead (`--fps 15`, no `LWE_FIXED_TIMESTEP`, delay in frames = seconds x 15): 2.2 at 4 s, 11.8 at 2 s,
  14.9 at 8 s.
- `probes/state_machine.py make <dir> <variant>` - WE 2.9 model state machines and blend animations: a 3 bone strip compiled by the real resourcecompiler64 (needs the WineHQ 11.0 rig) with a machine or blend in its model json, played by a 3D model layer; the layer script logs every state change with its entry time, the animation events and the script call answers (`queued`, `forced`, `immediate`, `fixed`, `calls`), the pose variants (`blend1d`, `blend2d`, `blend2dout`, `fade`) bend the strip by still clips. Render ours with `FPS=15` like the rig; `fade` logs the crossfade time at its pause because WE frame times are not exact. All 9 matched live WE 2.9 on 2026-12-14.
- `probes/root_motion.py make <dir> <case>` - WE 2.9 root motion of a model: laps, reverse, jumps, turned parents, a crossfade and a blend; the script prints the summed deltas. Small differences are one frame of phase.
- `probes/clock_calls.py make <dir> <case>` - time-of-day and linked global animations, camera path entries and their calls, spaces at the start of text lines. Render ours with `FPS=15` and at the capture's time (`DELAY=200` for `calls` and `linkevents`), compare with `line_diff.py`.
- `probes/script_throws.py make <dir>` - what a script still does after one of its functions threw (`line_diff.py`, 8 lines).
- `probes/model_bone_boxes.py` - particles dropped onto a model's bone boxes, one of them hidden by the clip's appearance.
- `probes/path_place.py make <dir> images|texts` / `read <we frame> <ours png> images|texts` - where images and texts bent along a
  path lie: the path object stands in for their parent (origin, angles, scale, its own parent), children keep to the unbent place
- `probes/particle_renderers.py make <dir>` - particle files with several renderers, unknown ones and an empty list: every known one draws in the file's order, the last rope trail's length and segments count for all; `read <frame>...` prints the lit pixels per cell.
- `probes/particle_defaults.py make <dir> flat|deep` - what emitters and the colour change take for keys their file leaves out in a 2D and in a 3D scene, and that a control point's own `angles` turn nothing; `read` prints the lit box and colour per cell.
- `probes/collision_kernels.py [--shape ...] [--rounds N] [--seed N]` - runs the size-aware particle collision kernels of wallpaper64.exe in an emulator and feeds the recorded cases to our `[.collisionkernels]` test.
- `probes/weights29.py <oracle case dir>...` / `--sheet N [seed]` - the editor's automatic bone weights against wallpaperui 2.9.74's own generator, loaded under Wine by `wine/sheet_driver.c` (`gen` builds the editor object and calls it, `joints` calls the joint segment builder): cases saved from the 2.8 editor (`<name>.png` and `<name>_puppet.json` in a folder each), or random puppet sheets (limbs over a body, pivots inside and outside, background limbs) whose hints and joint blends go to both, most with one or two bones added by hand whose old weights a sheet update carries over (the editor object's +2016 list, `WEIGHTS29_CARRY=0` leaves them out). Needs the WineHQ 11.0 rig and mingw. 2026-12-22: 13/13 cases, 40/40 sheets equal on every vertex, joint segments 59/59 equal; with carried bones 60/60 sheets.
- `probes/sheet_case.py <we project> <we temp/edit dir> <work dir>` - Puppet Sheet Creation against the real 2.9 editor: takes the cuts WE's editor left in `projects/temp/edit` and the pivot from its sheet metadata, runs `lwe-editor --sheet-case` (our whole flow, offscreen) and prints the puppet .mdl bytes that differ, the metadata keys that differ and how many mesh vertices match. The WE side comes from the Windows VM (2.9.74 runs there only with the software-adapter check patched). 2026-12-22, one arm limb: .mdl identical apart from the material name, 180/180 vertices and weights equal.
- `probes/puppet_case.py <we project> <work dir> [<puppet source.json> ...]` - puppets of the real editor imported by ours: each source is compiled as it is, read as Edit Puppet Warp settings, applied and compiled again, the number of differing .mdl bytes is printed
- `probes/gif_sheet.py` - sprite sheets of GIFs (uneven frame delays, frame counts and sizes) against resourcecompiler64 byte for byte
- `probes/graph_rules.py <work dir> [name ...]` - state machines, blend parameters and blend animations with missing, doubled or out of range entries through resourcecompiler64 and `lwe-editor-tool`, byte for byte (`JOBS=6`: about 20 s); it shows what the compiler drops without a message
- `probes/obj_random.py [work dir] [first seed] [count]` - random Wavefront models through resourcecompiler64 and `lwe-editor-tool obj` byte for byte (seeds from 1000 on: vertex colours, third texture coordinates, continuations, CR LF, no library)
- `probes/mutate_json.py <family | work dir> [work dir [first [last]]]` - random changes of valid puppet sources through resourcecompiler64 and `lwe-editor-tool mdl` byte for byte (`MUTATE=valid` keeps them compilable)
- `probes/float_numbers.py <probe work dir> [work dir] [every nth]` - the same sources with every whole number written as a float
- `probes/appearance_refusals.py <compile_appearances work dir> [work dir]` - odd appearance keys and ids: both refuse them or both files are the same
- `probes/soft_sheets.py [work dir [first [last]]]` - puppet sheets with soft alpha, byte for byte
- `probes/appearance_sheet.py [work dir] [variant...]` - formats and sizes of a sheet with appearances
- `probes/clock_kernels.py` - the clip clock of wallpaper64.exe in an emulator against ours
- `probes/morph_ssao.py`, `probes/appearance_masks.py` - morphed normals in the ultra SSAO prepass, clipping masks with hidden appearances, live
- `probes/path_points.py make <dir> [frame]` / `read <picture>` - animated and scripted points of a path, one whole path animation
- `probes/fuzz_puppet.py [first seed [end seed [work dir]]]` - random puppets (rigs, poses, constraints, clips, shapes, masks, channels, painted
  meshes) against resourcecompiler64 byte for byte
- `probes/fuzz_skel.py [first seed [end seed [work dir]]]` - the same for random rigged FBX files with cut and looped clips;
  `probes/compile_topology.py <work dir> random<N>...` for random splice edges
- `probes/compile_tracks.py <project>/models/<name>_puppet.json <picture> <work dir> [case...]` - opacity and depth offset keys of puppet clips against resourcecompiler64 byte for byte
- `probes/compile_animated.py <work dir> [case...]` - puppets on animated textures against resourcecompiler64: which frames it refuses and the .mdl byte for byte. 2026-12-25: 22 of 22 the same.
- `probes/sound_broken.py make <dir>` - sounds that cannot be opened, live in both engines with and without a sound card: WE drops the file as long as there is a playback device, like this engine. 2026-12-25: 10 of 10 the same.
- `probes/path_follow.py make <dir>` / `read <we frame> <ours png>` - layers on paths, also below a path without a source, with `pathsource` 0 (the parent's path) and with another path as source. WE's own window in the middle covers f2 and f11. 2026-12-25: the others on the same pixel.
- `probes/path_choices.py make <dir>` / `compare <dir> <we scenes> <work dir>` - what choosing a path, bending along one or changing the parent writes into the layer, WE's editor window (choices made by hand, scene.json copied out after each) against `lwe-editor --path-case`. 2026-12-26: 29 of 29 the same, 2D, 3D and a layer on the bone attachment of a still and an animated puppet.
- `probes/puppet_resize.py make <share folder> <project>` / `compare <project> <project WE saved>` - puppets whose picture got another size: the project is opened once in WE's editor (it rewrites the puppets at once), the files it wrote against `lwe-editor-tool puppet-resize`. 2026-12-26: 8 of 8 the same (turned root, second root, empty tracks, locked mesh, appearances, a sheet that became too small).
- `probes/ground_mesh.py <work dir> [pictures] [first seed]` - ground meshes of Quick Effects (rain / snow curtain, sheet, fog) from random depth pictures, wallpaperui.dll under Wine (`wine/ground_driver.c`) against `lwe-editor-tool groundmesh`, with the next picture as control, and the fog's relief picture. 2026-12-25: 60 of 60 meshes the same, 49 of 49 relief pictures (green at most one step off).
- `probes/run_groups.sh <group>...` - one command for `api_cases.py` groups: make, render in live WE and in this engine, `probes/line_diff.py` prints which text lines differ (ink compared with a 2 px tolerance; a wrapped line that is indented differently is not a difference, WE's text drops leading blanks), `OUT=<dir>` keeps the pictures. `material_this.py` writes what `thisObject` is in the script of an image material constant. Groups added 2026-11-14: `depthtest`, `enumjson` (JSON enum strings read back through the table), `meshshape`, `propfuzz9`, `meshmethods1/2` (a 3D model layer made from item 2828779339's `N square.mdl`), `animlayer1`-`4` (the IAnimationLayer of the puppet in item 3641773698).
- `probes/linear_dodge.py make <dir>` / `read <we frame> <ours png>` - `colorBlendMode` 31 on image layers: plain tiles, a shrunken mipmapped picture, a tint effect, overlap, brightness and alpha 0.5 over black, with mode 0 controls (2026-12-06: every case within 1.2 mean of live WE).
- `probes/tex_native.py <lwe-editor-tool> <work dir> [filter]` - the texture compiler against resourcecompiler64 byte for byte: rgba8888 textures that keep PNG / JPEG levels, bleed, `croptransparent`, `cropandresize`, a frame sequence. WE's files stay in the work dir and are reused. 2026-12-23: 25 of 25 identical.
- `probes/compile_psd.py <work dir> [psd...]` - a puppet imported from a PSD, compiled by us and by resourcecompiler64 (needs psd-tools, `PYTHON=` names the interpreter: `python3 -m venv <dir>`, `<dir>/bin/pip install psd-tools`, `PYTHON=<dir>/bin/python`). `lwe-editor --psd-case <folder>` reimports `<folder>/again.psd` into a project of WE's editor and saves the result to `<folder>/ours`.
- `probes/still_image.py make <root>` / `config <we28 config.json> <root>` / `ours <root> <engine> <out>` / `read <refs> <out>` - picture wallpapers (project type 5): the five alignment modes, schemecolor bars, transparency, a picture shrunk more than twice, JPEG 4:4:4 and 4:2:0. WE takes the mode only from the user's settings, so `config` adds a saved preset `still` per case (back up config.json, `PRESET_SCHEME=1` puts the schemecolor into it too) and WE runs with `WE_EXTRA_ARGS="-preset still"`. Ours renders at WE's 1920x1058 client size, `read` compares the visible 1916x1050. 2026-12-06: every PNG case 0 differing pixels; JPEG differs by decoder (libjpeg 9c in WE's FreeImage).
- `probes/freeimage/freeimage_oracle.c` - WE's picture loader as an oracle: loads a file with the install's `bin/FreeImage64.dll` the way resourceutil64 does for picture wallpapers (`FreeImage_Load` flags 10 = JPEG_ACCURATE | JPEG_EXIFROTATE, `FreeImage_ConvertTo32Bits`) and writes `width height\n` + BGRA top row first. Build: `python3 -m ziglang cc -target x86_64-windows-gnu -O2 -o freeimage_oracle.exe freeimage_oracle.c`; run under Wine with `Z:` paths. 2026-12-06: its JPEG output equals live WE's window to the pixel (4:2:0 too), EXIF orientations 1-8 are the standard transposes, a PNG `gAMA` is applied against screen gamma 2.2 (1.0: 128 -> 186), an sRGB / 1/2.2 one is not.
- `probes/hemisphere_ortho.py make <root>` / `read <we frame> <ours 9100040> <ours 9100041> [side.png]` - hemisphere ambient of a generic4 model in an orthographic scene (3797107170's model, sky red, ambient green; 9100041 swaps them = a reflected up vector). 2026-12-06: ours 0.05 from live WE, the reflected variant 20.
- `probes/reflection_probe.py make <dir> [--v4]` - static scene for WE's reflection setting (Knight's background and reflective sheet, fixed lights, no animation): render it with `render_we.py` after setting `general.user.reflection` of both users in `we28/config.json` to true and to false (put the config back), and with this engine with `--reflections on` and `off` (`headless_render.sh`); same frames in both engines, so the pictures can be compared pixel by pixel. It found the missing tangent frame mirror of genericimage2.
- Windows VM settings: live WE there runs as profile `we` of `C:\winvm\we28\config.json`, post-processing `disabled` (the Wine rig's own profile has `enabled`). Render ours with `OURS_ARGS="--post-processing disabled"` when comparing with a VM frame, bloom scenes are brighter otherwise (3800262433).

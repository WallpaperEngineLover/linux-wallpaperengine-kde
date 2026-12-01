#!/bin/bash
# usage: render_ours.sh <outdir> [ids...]  (default: every scene/preset item in the scan.py database)
# FPS=<n> renders at that rate (default 30; WE's rig runs at 15, physics depends on the frame time)
# headless GPU render at WE's window size (1920x1058), frame 600 @30fps -> <outdir>/<id>.png + .log
# LWE=<dir with linux-wallpaperengine + its lib .so> picks the build (default: this checkout's build/output)
# the renders use --msaa x2 and --allow-parallax-overflow like the rig's WE (alphatocoverage sprites go black without msaa)
# CLOCK_REFS=<dir of WE frames> starts each render's wall clock at the time its WE frames were captured and lets it run (clock text, day/night
# scenes, scripts timed with Date.now())
# RENDER_SIZE=1284x781 renders at the Windows VM window's size (winvm/scene_shot.sh crops that client)
# OURS_ARGS="--shadows high" adds engine arguments to every render
# audio goes to dead sockets: the engine captures from the desktop's audio server even with --silent
W=${LWE_WORKSHOP_DIR:-/workspace/SteamLibrary/steamapps/workshop/content/431960}
A=${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}
LIB=${LWE_LIBRARY_DIR:-$HOME/.local/share/lwe-library}
SRC=$(cd "$(dirname "$0")/../.." && pwd)
LWE=${LWE:-$SRC/build/output}
OUT=$1; shift; mkdir -p "$OUT"
# a copy under another name so we_manager's shutdown pkill doesn't hit it
cp -f $LWE/linux-wallpaperengine $LWE/lwe-regress-bin
# web and video wallpapers can't be compared (see README) and only add CEF/mpv crashes, ALL_TYPES=1 keeps them
ids=("$@"); [ ${#ids[@]} -eq 0 ] && ids=($(python3 -c "
import json, os
items = json.load(open('$LIB/features.json'))
keep = os.environ.get('ALL_TYPES') == '1'
print(' '.join(sorted(i for i, v in items.items() if keep or v['info'].get('type') not in ('web', 'video'))))"))
# renders are paced at 30 fps (600 frames = 20 s of wall clock each), so they run JOBS at a time (default 6).
# headless_render.sh gives every render its own runtime dir; its D-Bus shim is built once up front
[ -f /tmp/dbus_noop_shim.so ] || gcc -shared -fPIC -o /tmp/dbus_noop_shim.so $SRC/tools/dbus_noop_shim.c -ldl
# WE's pointer on :98 (960,540 = client 956,510 of its 1920x1058 window), fractions from the bottom: 956/1920, (1058-510)/1058.
export LWE_HEADLESS_CURSOR=${LWE_HEADLESS_CURSOR:-0.49792,0.51796}
render_one() {
  local id=$1 clock=
  [ -n "${CLOCK_REFS:-}" ] && clock=$(stat -c %Y "$CLOCK_REFS/$id"/f000* 2>/dev/null | head -1)
  LWE_FIXED_CLOCK=$clock LWE_CLOCK_RUNNING=${clock:+1} PULSE_SERVER=unix:/nonexistent-pulse PIPEWIRE_REMOTE=/nonexistent-pipewire \
  HEADLESS_RENDER_SIZE=${RENDER_SIZE:-1920x1058} HEADLESS_RENDER_DELAY=${DELAY:-600} HEADLESS_RENDER_TIMEOUT=90 LD_LIBRARY_PATH=$LWE${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH} \
    $SRC/tools/headless_render.sh $LWE/lwe-regress-bin "$OUT/$id.png" --assets-dir $A --fps ${FPS:-30} --msaa x2 --allow-parallax-overflow --silent $OURS_ARGS $W/$id > "$OUT/$id.log" 2>&1 < /dev/null
  echo "ours $id rc=$? $( [ -f "$OUT/$id.png" ] && echo ok || echo NO-PNG)"
}
export -f render_one
export SRC LWE OUT A W DELAY FPS CLOCK_REFS OURS_ARGS
printf '%s\n' "${ids[@]}" | xargs -P "${JOBS:-6}" -I{} bash -c 'render_one {}'

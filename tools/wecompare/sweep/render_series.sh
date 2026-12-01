#!/bin/bash
# render_series.sh <scene dir> <out dir> <timestep s> <fps> <frame numbers...>
# Ours rendered headless at a fixed timestep, one png per frame number (<out>/f<N>.png, frame N is N * timestep seconds after the
# load), two at a time. Use 1/15 s (0.0666666667, --fps 15) against the rig's WE: its physics steps per frame, a 1/30 s step gives
# false mismatches for drag, gravity and angular force. Needs the build in build/output.
SCENE=$(realpath "$1"); OUT=$(realpath -m "$2"); TS=$3; FPS=$4; shift 4
SRC=$(cd "$(dirname "$0")/../../.." && pwd)
A=${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}
mkdir -p "$OUT"; cp -f $SRC/build/output/linux-wallpaperengine $SRC/build/output/lwe-regress-bin
one() { fr=$1
  LWE_FIXED_TIMESTEP=$TS LWE_HEADLESS_CURSOR=0.49792,0.51796 PULSE_SERVER=unix:/nonexistent-pulse HEADLESS_RENDER_SIZE=1920x1058 \
  HEADLESS_RENDER_DELAY=$fr HEADLESS_RENDER_TIMEOUT=90 LD_LIBRARY_PATH=$SRC/build/output \
  $SRC/tools/headless_render.sh $SRC/build/output/lwe-regress-bin "$OUT/f$fr.png" --assets-dir $A --fps $FPS --msaa x2 --allow-parallax-overflow --silent "$SCENE" > /dev/null 2>&1; }
export -f one; export SRC A SCENE OUT TS FPS
printf '%s\n' "$@" | xargs -P 2 -I{} bash -c 'one {}'
echo done > "$OUT/DONE"

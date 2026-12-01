#!/bin/bash
# probe_cases.sh <out dir> <probe.py in probes/> <case...>
#
# For probes with `make <dir> <case>` and `read <we frame> <ours png>` (fog_scene.py, ...): one scene per case, live WE frames, ours at
# 15 fps, the probe's own `read` per case appended to <out>/results.txt as `<case> <read output>`. One WE at a time.
# EXTRA_WE="..." is passed to render_we.py through WE_EXTRA_ARGS (a preset name), OURS_ARGS goes to the engine (render_ours.sh).
# OURS_FPS and OURS_DELAY set the frame rate and frame count of our render (default 15 and 300; 30 and 135 is about the 4.5 s WE frames are taken at)
OUT=$(realpath -m "$1"); PROBE=$2; shift 2
HERE=$(cd "$(dirname "$0")" && pwd); T=$HERE/..
mkdir -p "$OUT/scenes" "$OUT/ours"
export WE_WINE_DIR=${WE_WINE_DIR:-$HOME/.local/share/wine11/opt/wine-stable} WE_PREFIX=${WE_PREFIX:-$HOME/.local/share/we_live/wineprefix11}
REFS=${REFS:-$HOME/.local/share/we_live/refs_sweep}
for c in "$@"; do
  n=$(basename $PROBE .py)_$c
  rm -rf "$OUT/scenes/$n" "$REFS/$n"
  python3 $T/probes/$PROBE make "$OUT/scenes/$n" $c > "$OUT/$n.make.log" 2>&1 || { echo "$c make-failed" >> "$OUT/results.txt"; continue; }
  FORCE=1 REFS=$REFS python3 $T/render_we.py "$OUT/scenes/$n" > "$OUT/$n.we.log" 2>&1
  FPS=${OURS_FPS:-15} DELAY=${OURS_DELAY:-300} JOBS=1 LWE_WORKSHOP_DIR="$OUT/scenes" $T/render_ours.sh "$OUT/ours" $n > "$OUT/$n.ours.log" 2>&1
  we=$(ls $REFS/$n/f004* 2>/dev/null | head -1)
  if [ -z "$we" ] || [ ! -f "$OUT/ours/$n.png" ]; then echo "$c missing-frames" >> "$OUT/results.txt"; continue; fi
  python3 $T/probes/$PROBE read "$we" "$OUT/ours/$n.png" 2>&1 | sed "s/^/$c /" >> "$OUT/results.txt"
done
echo ALLDONE >> "$OUT/results.txt"

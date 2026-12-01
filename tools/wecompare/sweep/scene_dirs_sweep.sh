#!/bin/bash
# scene_dirs_sweep.sh <out dir> <name=scene dir | name=@assets relative dir>...
#
# assets_scenes_sweep.sh with the scene name given and the fine scan skipped when the coarse one already reaches 1.5 or less: each scene is
# copied (WE writes shader caches into the folder), run in live WE (render_we.py) and in ours at 15 .. 450 frames (phase_scan.py), then
# around the best frame, and `<name> <best mean difference> <ours frame> <scan>` is appended to <out>/results.txt (ALLDONE at the end).
# The best pair is <out>/ps/<name>.png or <out>/ps_fine/<name>.png (WE | ours). One WE at a time.
OUT=$(realpath -m "$1"); shift
HERE=$(cd "$(dirname "$0")" && pwd); T=$HERE/..
A=${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}
mkdir -p "$OUT/scenes" "$OUT/ps" "$OUT/ps_fine"
export WE_WINE_DIR=${WE_WINE_DIR:-$HOME/.local/share/wine11/opt/wine-stable} WE_PREFIX=${WE_PREFIX:-$HOME/.local/share/we_live/wineprefix11}
REFS=${REFS:-$HOME/.local/share/we_live/refs_sweep}
for spec in "$@"; do
  n=${spec%%=*}; dir=${spec#*=}
  case "$dir" in @*) dir=$A/${dir#@};; esac
  [ -d "$dir" ] || { echo "$n missing-dir" >> "$OUT/results.txt"; continue; }
  rm -rf "$OUT/scenes/$n" "$REFS/$n"; cp -r "$dir" "$OUT/scenes/$n"
  find "$OUT/scenes/$n" -name blobsSM40 -type d -exec rm -rf {} + 2>/dev/null
  FORCE=1 REFS=$REFS python3 $T/render_we.py "$OUT/scenes/$n" > "$OUT/$n.we.log" 2>&1
  REFS=$REFS LWE_WORKSHOP_DIR="$OUT/scenes" python3 $T/phase_scan.py "$OUT/ps" --jobs 2 --frames $(seq -s, 15 15 450) $n > "$OUT/$n.ps.log" 2>&1
  read best bestdiff < <(python3 -c "
import json
r = json.load(open('$OUT/ps/phase.json')).get('$n', {})
print(r.get('best_frame', 15), r.get('best_diff', 999))" 2>/dev/null || echo "15 999")
  if python3 -c "import sys; sys.exit(0 if float('$bestdiff') > 1.5 else 1)"; then
    lo=$((best-14)); [ $lo -lt 1 ] && lo=1
    REFS=$REFS LWE_WORKSHOP_DIR="$OUT/scenes" python3 $T/phase_scan.py "$OUT/ps_fine" --jobs 2 --frames $(seq -s, $lo $((best+14))) $n > /dev/null 2>&1
  fi
  python3 - "$OUT" "$n" >> "$OUT/results.txt" <<'PY'
import json, sys
out, n = sys.argv[1:3]
best = None
for sub in ('ps', 'ps_fine'):
    try:
        r = json.load(open('%s/%s/phase.json' % (out, sub)))[n]
    except Exception:
        continue
    if 'best_diff' in r and (best is None or r['best_diff'] < best[0]):
        best = (r['best_diff'], r['best_frame'], sub)
print(n, best[0] if best else 'none', best[1] if best else '-', best[2] if best else '-')
PY
done
echo ALLDONE >> "$OUT/results.txt"

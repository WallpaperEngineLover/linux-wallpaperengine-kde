#!/bin/bash
# assets_scenes_sweep.sh <out dir> <scene dirs (absolute, or relative to the WE assets folder)...>
#
# The scenes WE ships in its own assets folder (scenes/particleelementpreviews/<element>, presets/<kind>/preview*, effects/<effect>/preview):
# one authored scene per particle element, preset or effect, made by the WE developers, so they exercise the things no workshop
# item uses. Each is copied (WE writes shader caches into the folder), run in live WE and ours, ours scanned over time
# (phase_scan.py) and the best whole frame difference per scene is appended to <out>/results.txt:
#     <scene> <best mean difference> <ours frame>
# Random particles never reach 0, look at <out>/ps/<scene>.png (WE | ours) for every scene above about 1.
OUT=$(realpath -m "$1"); shift
HERE=$(cd "$(dirname "$0")" && pwd); T=$HERE/..
A=${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}
mkdir -p "$OUT/scenes" "$OUT/ps" "$OUT/ps_fine"
export WE_WINE_DIR=${WE_WINE_DIR:-$HOME/.local/share/wine11/opt/wine-stable} WE_PREFIX=${WE_PREFIX:-$HOME/.local/share/we_live/wineprefix11}
REFS=${REFS:-$HOME/.local/share/we_live/refs_sweep}
for dir in "$@"; do
  [ -d "$dir" ] || dir=$A/$dir
  n=$(echo "${dir#$A/}" | tr '/' '_')
  rm -rf "$OUT/scenes/$n" "$REFS/$n"; cp -r "$dir" "$OUT/scenes/$n"
  find "$OUT/scenes/$n" -name blobsSM40 -type d -exec rm -rf {} + 2>/dev/null
  FORCE=1 REFS=$REFS python3 $T/render_we.py "$OUT/scenes/$n" > "$OUT/$n.we.log" 2>&1
  REFS=$REFS LWE_WORKSHOP_DIR="$OUT/scenes" python3 $T/phase_scan.py "$OUT/ps" --jobs 2 --frames $(seq -s, 15 15 450) $n > "$OUT/$n.ps.log" 2>&1
  best=$(python3 -c "import json;print(json.load(open('$OUT/ps/phase.json'))['$n'].get('best_frame',15))" 2>/dev/null || echo 15)
  lo=$((best-14)); [ $lo -lt 1 ] && lo=1
  REFS=$REFS LWE_WORKSHOP_DIR="$OUT/scenes" python3 $T/phase_scan.py "$OUT/ps_fine" --jobs 2 --frames $(seq -s, $lo $((best+14))) $n > /dev/null 2>&1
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

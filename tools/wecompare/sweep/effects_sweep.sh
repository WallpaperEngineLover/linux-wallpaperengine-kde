#!/bin/bash
# effects_sweep.sh <out dir> <variant: defaults|constants> <effect names...>
#
# One scene per effect (effects_static.py: the effect on Knight's background, its materials and shaders copied into the scene),
# live WE frames (render_we.py, five frames about 4 s after the load) and a phase scan of ours (phase_scan.py: ours rendered at
# many times, the time that fits each WE frame best is kept). `defaults` keeps the effect's own constants (time driven
# effects move), `constants` sets every constant a third of the way from its default to the end of its range and every speed to 0
# (what the library never exercises). The result per effect goes to <out>/results.txt:
#     <effect> <variant> <best whole frame mean difference> <ours frame>
# Differences up to about 0.3 at the best time are noise, filmgrain, vhs and nitro are random and need statistics
# over several frames. One WE at a time, run it in the background and read <out>/results.txt.
OUT=$(realpath -m "$1"); VARIANT=$2; shift 2
HERE=$(cd "$(dirname "$0")" && pwd); T=$HERE/..
mkdir -p "$OUT/scenes" "$OUT/ps"
export WE_WINE_DIR=${WE_WINE_DIR:-$HOME/.local/share/wine11/opt/wine-stable} WE_PREFIX=${WE_PREFIX:-$HOME/.local/share/we_live/wineprefix11}
REFS=${REFS:-$HOME/.local/share/we_live/refs_sweep}
for e in "$@"; do
  n=${VARIANT:0:1}_$e
  rm -rf "$OUT/scenes/$n" "$REFS/$n"
  extra=""; [ "$VARIANT" = defaults ] && extra=--defaults
  python3 $T/probes/effects_static.py make "$OUT/scenes/$n" $e $extra > /dev/null 2>&1 || { echo "$e $VARIANT make-failed" >> "$OUT/results.txt"; continue; }
  FORCE=1 REFS=$REFS python3 $T/render_we.py "$OUT/scenes/$n" > "$OUT/$n.we.log" 2>&1
  REFS=$REFS LWE_WORKSHOP_DIR="$OUT/scenes" python3 $T/phase_scan.py "$OUT/ps" --jobs 2 --frames $(seq -s, 15 15 450) $n > "$OUT/$n.ps.log" 2>&1
  best=$(python3 -c "import json;print(json.load(open('$OUT/ps/phase.json'))['$n'].get('best_frame',15))" 2>/dev/null || echo 15)
  lo=$((best-14)); [ $lo -lt 1 ] && lo=1
  REFS=$REFS LWE_WORKSHOP_DIR="$OUT/scenes" python3 $T/phase_scan.py "$OUT/ps_fine" --jobs 2 --frames $(seq -s, $lo $((best+14))) $n > /dev/null 2>&1
  python3 - "$OUT" "$n" "$e" "$VARIANT" >> "$OUT/results.txt" <<'PY'
import json, sys
out, n, e, variant = sys.argv[1:5]
best = None
for sub in ('ps', 'ps_fine'):
    try:
        r = json.load(open('%s/%s/phase.json' % (out, sub)))[n]
    except Exception:
        continue
    if 'best_diff' in r and (best is None or r['best_diff'] < best[0]):
        best = (r['best_diff'], r['best_frame'])
print(e, variant, best[0] if best else 'none', best[1] if best else '-')
PY
done
echo ALLDONE >> "$OUT/results.txt"

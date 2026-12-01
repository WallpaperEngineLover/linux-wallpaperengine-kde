#!/bin/bash
# combos_sweep.sh <out dir> <plan.json from combo_plan.py> [scene names...]
#
# One scene of the plan at a time (probes/effects_static.py make --spec ...: 20 tiles, each an effect with one combo value), live WE
# frames (render_we.py), ours rendered once (render_ours.sh at 15 fps like the rig's WE, the constants of the tiles keep every speed at 0)
# and the per tile whole difference (effects_static.py read) appended to <out>/results.txt:
#     <scene> <tile> mean diff <d> big <share of pixels over 30>  {constants and combos}
# A tile far above its neighbours is the finding, compare it with the same effect's default tile of the constants sweep. One WE at a time.
OUT=$(realpath -m "$1"); PLAN=$(realpath "$2"); shift 2
HERE=$(cd "$(dirname "$0")" && pwd); T=$HERE/..
mkdir -p "$OUT/scenes" "$OUT/ours"
export WE_WINE_DIR=${WE_WINE_DIR:-$HOME/.local/share/wine11/opt/wine-stable} WE_PREFIX=${WE_PREFIX:-$HOME/.local/share/we_live/wineprefix11}
REFS=${REFS:-$HOME/.local/share/we_live/refs_sweep}
names=("$@"); [ ${#names[@]} -eq 0 ] && names=($(python3 -c "import json;print(' '.join(s['name'] for s in json.load(open('$PLAN'))))"))
for n in "${names[@]}"; do
  args=$(python3 -c "
import json, shlex
for s in json.load(open('$PLAN')):
    if s['name'] == '$n':
        print(' '.join('--spec ' + shlex.quote(x) for x in s['specs']))")
  rm -rf "$OUT/scenes/$n" "$REFS/$n"
  eval python3 $T/probes/effects_static.py make "$OUT/scenes/$n" $args > "$OUT/$n.make.log" 2>&1 || { echo "$n make-failed" >> "$OUT/results.txt"; continue; }
  FORCE=1 REFS=$REFS python3 $T/render_we.py "$OUT/scenes/$n" > "$OUT/$n.we.log" 2>&1
  FPS=15 DELAY=300 JOBS=1 LWE_WORKSHOP_DIR="$OUT/scenes" $T/render_ours.sh "$OUT/ours" $n > "$OUT/$n.ours.log" 2>&1
  we=$(ls $REFS/$n/f004* 2>/dev/null | head -1)
  if [ -z "$we" ] || [ ! -f "$OUT/ours/$n.png" ]; then echo "$n missing-frames we=$we" >> "$OUT/results.txt"; continue; fi
  python3 $T/probes/effects_static.py read "$we" "$OUT/ours/$n.png" "$OUT/scenes/$n" | sed "s/^/$n /" >> "$OUT/results.txt"
done
echo ALLDONE >> "$OUT/results.txt"

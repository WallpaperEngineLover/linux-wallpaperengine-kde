#!/bin/bash
# usage: rescore.sh <work dir>
# whole library against fresh WE frames, resumable: WE frames (items that have them are skipped), our renders at 15 fps
# like the rig's WE, then compare.py; <work dir>/refs, ours, review, scores.json. Web and video items are left out.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${1:?work dir}
LIB=${LWE_LIBRARY_DIR:-$HOME/.local/share/lwe-library}
mkdir -p "$WORK/refs" "$WORK/ours" "$WORK/review"
ids=$(python3 -c "
import json
d = json.load(open('$LIB/features.json'))
print(' '.join(sorted(i for i, v in d.items() if v['info'].get('type') not in ('web', 'video'))))")
bash "$HERE/wine/we_display.sh" || exit 1
REFS="$WORK/refs" python3 "$HERE/render_we.py" $ids
missing=$(for i in $ids; do [ -f "$WORK/ours/$i.png" ] || echo $i; done)
[ -n "$missing" ] && FPS=15 DELAY=300 JOBS=${JOBS:-4} "$HERE/render_ours.sh" "$WORK/ours" $missing
REFS="$WORK/refs" python3 "$HERE/compare.py" "$WORK/ours" "$WORK/review" > "$WORK/compare.log" 2>&1
tail -3 "$WORK/compare.log"

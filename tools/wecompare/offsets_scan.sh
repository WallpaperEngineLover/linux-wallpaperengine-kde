#!/bin/bash
# usage: offsets_scan.sh <work dir> <refs dir> <ids file> [delays]
# Renders the listed items at several times after load (15 fps, the wall clock started at the capture time of the WE frames
# in <refs dir>, like render_ours.sh with CLOCK_REFS), scores every set against the WE frames and prints the best score per
# item. Resumable: finished renders are kept. <work dir>/ours_d<delay>, review_d<delay>, best.json.
# DELAYS defaults to the offsets of the 2026-11-18 library pass: 2, 3, 4, 6, 8, 12 and 20 s after load.
# JOBS (default 3) renders at a time, keep it low: a heavy scene under load times out of the 90 s render limit.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${1:?work dir}
REFS=${2:?refs dir}
IDS=${3:?ids file}
DELAYS=${4:-"30 45 60 90 120 180 300"}
for d in $DELAYS; do
    out="$WORK/ours_d$d"
    mkdir -p "$out"
    todo=$(for i in $(cat "$IDS"); do [ -f "$out/$i.png" ] || echo "$i"; done)
    [ -n "$todo" ] && FPS=15 DELAY=$d JOBS=${JOBS:-3} CLOCK_REFS="$REFS" "$HERE/render_ours.sh" "$out" $todo > "$WORK/ours_d$d.out" 2>&1
    REFS="$REFS" python3 "$HERE/compare.py" "$out" "$WORK/review_d$d" $(cat "$IDS") > "$WORK/compare_d$d.log" 2>&1
done
python3 -I - "$WORK" $DELAYS <<'EOF'
import json, sys
work, delays = sys.argv[1], sys.argv[2:]
best = {}
for d in delays:
    try:
        scores = json.load(open('%s/review_d%s/scores.json' % (work, d)))
    except (OSError, ValueError):
        continue
    for item, v in scores.items():
        if 'diff' not in v:
            continue
        if item not in best or v['diff'] < best[item][0]:
            best[item] = (v['diff'], d)
json.dump(best, open(work + '/best.json', 'w'), indent=1)
bands = {'<=1': 0, '1-3': 0, '3-5': 0, '>5': 0}
for diff, _ in best.values():
    bands['<=1' if diff <= 1 else '1-3' if diff <= 3 else '3-5' if diff <= 5 else '>5'] += 1
print(len(best), 'items, best of', ' '.join(delays), bands)
EOF

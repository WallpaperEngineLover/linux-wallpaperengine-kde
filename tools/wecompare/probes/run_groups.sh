#!/bin/bash
# usage: run_groups.sh <api_cases group>...
# makes each group's scene, renders it in live WE (render_we.py) and in this engine (render_ours.sh) and prints what
# line_diff.py finds; differing lines go to $OUT/ld_<group>_<n>.png, stacks of every line to $OUT/lp_<group>_{we,ours}_0.png.
# OURS_ONLY=1 reuses the WE frames of an earlier run, OUT defaults to a fresh folder under $TMPDIR.
cd "$(dirname "$0")/.." || exit 1
OUT=${OUT:-${TMPDIR:-/tmp}/lwe-groups}
mkdir -p "$OUT"
for g in "$@"; do rm -rf "${OUT:?}/${g:?}"; python3 probes/api_cases.py make "$OUT/$g" "$g" || exit 1; done
if [ -z "$OURS_ONLY" ]; then FORCE=1 python3 render_we.py $(for g in "$@"; do echo "$OUT/$g"; done) 2>&1 | tail -n $#; fi
LWE_WORKSHOP_DIR=$OUT JOBS=1 ./render_ours.sh "$OUT/ours" "$@" 2>&1 | tail -n $#
REFS=${REFS:-${WE_LIVE_DIR:-$HOME/.local/share/we_live}/refs}
for g in "$@"; do
  echo "== $g"
  we=$(ls "$REFS/$g"/f004_*.png 2>/dev/null | head -1)
  [ -n "$we" ] || { echo "no WE frame in $REFS/$g"; continue; }
  python3 probes/line_pairs.py "$we" "$OUT/ours/$g.png" "$OUT/lp_$g" 26 --stacks 2>&1 | tail -1
  python3 probes/line_diff.py "$we" "$OUT/ours/$g.png" --write "$OUT/ld_$g" | tail -3
done

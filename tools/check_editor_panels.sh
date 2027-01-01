#!/bin/bash
# Opens every editable scene of the Workshop library in lwe-editor (offscreen, never on a real display) and selects each object in turn,
# so every property panel is built: none may crash or throw. Prints the failures and "of N: ok=.. bad=..".
# JOBS scenes at a time (3).
# usage: tools/check_editor_panels.sh <lwe-editor> [workshop content folder]
set -u

. "$(dirname "$0")/lib/env.sh"
ulimit -c 0

editor=${1:?usage: check_editor_panels.sh <lwe-editor> [workshop content folder]}
library=${2:-${LWE_WORKSHOP_DIR:-}}

[ -n "$library" ] || { echo "give the Workshop content folder or set LWE_WORKSHOP_DIR" >&2; exit 2; }

work=$(mktemp -d)

trap 'rm -rf "$work"' EXIT

run () {
    offscreen_qt LWE_WORKSHOP_DIR="$library" timeout 120 "$editor" "$@"
}

check () {
    local id=$1 out status=0

    out=$(run "$library/$id" --workspace "$work/$id" --select-all 2>&1) || status=$?
    out=$(tail -1 <<< "$out")
    rm -rf "${work:?}/$id"

    if [ $status -eq 0 ] && grep -q "panels built" <<< "$out"; then
        echo "ok $id $out"
    else
        echo "FAIL $id: $out (exit $status)"
    fi
}

export -f check run offscreen_qt
export editor library work

run --list-library 2>/dev/null | awk '$2=="scene" && $3=="editable"{print $1}' \
    | xargs -P "${JOBS:-3}" -I{} bash -c 'check {}' > "$work/results"

[ -z "${RESULTS:-}" ] || cp "$work/results" "$RESULTS"
total=$(wc -l < "$work/results")
bad=$(grep -c '^FAIL' "$work/results")

grep '^FAIL' "$work/results"
echo "of $total: ok=$((total - bad)) bad=$bad"
[ "$total" -gt 0 ] && [ "$bad" -eq 0 ]

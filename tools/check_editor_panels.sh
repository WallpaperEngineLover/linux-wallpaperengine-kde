#!/bin/bash
# Opens every editable scene of the Workshop library in lwe-editor (offscreen, never on a real display) and selects each object in turn,
# so every property panel is built: none may crash or throw. Prints the failures and "of N: ok=.. bad=..".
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

ok=0
bad=0
total=0

for id in $(run --list-library 2>/dev/null | awk '$2=="scene" && $3=="editable"{print $1}'); do
    total=$((total + 1))
    out=$(run "$library/$id" --workspace "$work/ws" --select-all 2>&1 | tail -1)

    if echo "$out" | grep -q "panels built"; then
        ok=$((ok + 1))
    else
        bad=$((bad + 1))
        echo "FAIL $id: $out"
    fi

    rm -rf "$work/ws"
done

echo "of $total: ok=$ok bad=$bad"
[ "$bad" -eq 0 ]

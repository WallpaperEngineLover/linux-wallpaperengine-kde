#!/bin/bash
# Runs the Qt editor's smoke check offscreen (never on a real display): a new project and a project folder made with lwe-editor-tool.
# With LWE_ASSETS_DIR set (and linux-wallpaperengine next to lwe-editor) it also draws the preview and checks that an edit changes it.
# usage: tools/check_editor.sh <lwe-editor> <lwe-editor-tool>
set -e
ulimit -c 0

. "$(dirname "$0")/lib/env.sh"

editor=${1:?usage: check_editor.sh <lwe-editor> <lwe-editor-tool>}
tool=${2:?usage: check_editor.sh <lwe-editor> <lwe-editor-tool>}
work=$(mktemp -d)
mkdir "$work/tmp"
export TMPDIR="$work/tmp"

# the editors run below the background jobs' shells, ending only those would leave them running
stop_jobs () {
    local job

    for job in $(jobs -p); do
        pkill -P "$job" || true
        kill "$job" 2> /dev/null || true
    done

    wait
}

trap 'stop_jobs; rm -rf "$work"' EXIT

run () {
    offscreen_qt "$editor" "$@"
}

# the live preview of a web page needs the engine's CEF (in a container no Chromium sandbox and libcef preloaded, like headless_render.sh)
empty_smoke () {
    if [ -n "${LWE_ASSETS_DIR:-}" ] && [ -f "$(dirname "$editor")/libcef.so" ]; then
        LWE_EDITOR_SMOKE_WEB=1 LWE_CEF_NO_SANDBOX=1 LWE_WEB_HOST_PRELOAD="$(cd "$(dirname "$editor")" && pwd)/libcef.so" run --smoke
    else
        run --smoke
    fi
}

mkdir "$work/empty"
TMPDIR="$work/empty" empty_smoke > "$work/empty.log" 2>&1 &
empty=$!

# takes every menu entry of the window once: no engine, settings of its own and an empty PATH, so that nothing is started
mkdir -p "$work/menus/bin"
env -u DBUS_SESSION_BUS_ADDRESS HOME="$work/menus" XDG_CONFIG_HOME="$work/menus" XDG_DATA_HOME="$work/menus" \
    XDG_CACHE_HOME="$work/menus" TMPDIR="$work/menus" bash -c '
        . "$1/lib/env.sh"; menu_editor=$2; PATH=$PATH offscreen_qt PATH="$3" "$menu_editor" --engine /nonexistent --smoke-menus
    ' _ "$(cd "$(dirname "$0")" && pwd)" "$(realpath "$editor")" "$work/menus/bin" > "$work/menus.log" 2>&1 &
menus=$!

"$tool" new "$work/project" Smoke 1920 1080 > /dev/null
run "$work/project" --smoke
run "$work/project" --smoke

if ! wait "$empty"; then
    cat "$work/empty.log"
    exit 1
fi

cat "$work/empty.log"

pids=()

for seed in 1 2 3; do
    cp -r "$work/project" "$work/stress$seed"
    run "$work/stress$seed" --stress 120 --seed $seed &
    pids+=($!)
done

failed=0

for pid in "${pids[@]}"; do
    wait "$pid" || failed=1
done

if [ "$failed" = 1 ]; then
    echo "editor: a stress run failed"
    exit 1
fi

if ! wait "$menus"; then
    cat "$work/menus.log"
    exit 1
fi

grep '^menus' "$work/menus.log"
echo "editor: PASS"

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

trap 'rm -rf "$work"' EXIT

run () {
    offscreen_qt "$editor" "$@"
}

# the live preview of a web page needs the engine's CEF (in a container no Chromium sandbox and libcef preloaded, like headless_render.sh)
if [ -n "${LWE_ASSETS_DIR:-}" ] && [ -f "$(dirname "$editor")/libcef.so" ]; then
    LWE_EDITOR_SMOKE_WEB=1 LWE_CEF_NO_SANDBOX=1 LWE_WEB_HOST_PRELOAD="$(cd "$(dirname "$editor")" && pwd)/libcef.so" run --smoke
else
    run --smoke
fi
"$tool" new "$work/project" Smoke 1920 1080 > /dev/null
run "$work/project" --smoke
run "$work/project" --smoke

for seed in 1 2 3; do
    run "$work/project" --stress 120 --seed $seed
done

echo "editor: PASS"

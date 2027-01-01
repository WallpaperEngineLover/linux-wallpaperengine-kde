#!/bin/bash
# The editor's GPU preview on a real EGL Wayland session: starts a private headless sway on the GPU's render node (nothing reaches
# the desktop), runs lwe-editor --smoke in it as a Wayland client with LWE_EDITOR_SMOKE_GL=1 (the engine's pictures arrive as
# dma-buf and the viewport draws them with GL; the smoke reads one back) and stops the session.
# usage: tools/check_editor_gl.sh <lwe-editor> <assets dir> [render node, default the first]
# Writes the window as it was drawn to $LWE_EDITOR_SMOKE_GL_PICTURE when that is set.
set -e
editor=${1:?usage: check_editor_gl.sh <lwe-editor> <assets dir> [render node]}
assets=${2:?usage: check_editor_gl.sh <lwe-editor> <assets dir> [render node]}
node=${3:-$(ls /dev/dri/renderD* | head -1)}
here=$(cd "$(dirname "$0")" && pwd)
ulimit -c 0

# a session of this run, another one named sway may be in use
LWE_DESKTOPS_DIR=$(mktemp -d /tmp/lwe-editor-gl.XXXXXX)
export LWE_DESKTOPS_DIR
trap 'python3 "$here/desktop_session.py" stop sway > /dev/null 2>&1 || true; rm -rf "$LWE_DESKTOPS_DIR"' EXIT
WLR_RENDER_DRM_DEVICE=$node WLR_RENDERER=gles2 python3 "$here/desktop_session.py" start sway > /dev/null
eval "$(python3 "$here/desktop_session.py" env sway)"
# no LWE_HEADLESS_DEVICE: the editor hands the engine the render node of its own EGL display
LWE_ASSETS_DIR=$assets LWE_EDITOR_SMOKE_GL=1 QT_QPA_PLATFORM=wayland timeout 600 "$editor" --smoke

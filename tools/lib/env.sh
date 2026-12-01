#!/bin/bash
# Shared by the check scripts: `. "$(dirname "$0")/lib/env.sh"`

# runs a command (VAR=value words first, like env) with Qt on the offscreen platform and no display, so that nothing
# opens on the user's real monitor
offscreen_qt () {
    env -u DISPLAY -u WAYLAND_DISPLAY QT_QPA_PLATFORM=offscreen "$@"
}

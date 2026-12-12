#!/bin/bash
# Shared by the check scripts: `. "$(dirname "$0")/lib/env.sh"`

# runs a command (VAR=value words first, like env) with Qt on the offscreen platform and no display, so that nothing
# opens on the user's real monitor
offscreen_qt () {
    env -u DISPLAY -u WAYLAND_DISPLAY QT_QPA_PLATFORM=offscreen "$@"
}

# starts the engine headless in the background on its own session bus: $1 is the work dir (the engine's pid goes to
# $1/pid, its output to $1/log), $2 the binary, the rest its arguments; the job is left in engine_job
launch_headless_engine () {
    local work=$1 binary=$2

    shift 2
    XDG_RUNTIME_DIR=$work XDG_SESSION_TYPE=headless WAYLAND_DISPLAY= DISPLAY= \
        dbus-run-session -- sh -c "echo \$\$ > $(printf '%q' "$work/pid"); exec $(printf '%q ' "$binary" "$@")" \
        > "$work/log" 2>&1 &
    engine_job=$!
}

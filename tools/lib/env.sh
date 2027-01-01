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
    XDG_RUNTIME_DIR=$work XDG_SESSION_TYPE=headless WAYLAND_DISPLAY='' DISPLAY='' \
        dbus-run-session -- sh -c 'echo $$ > "$1"; shift; exec "$@"' sh "$work/pid" "$binary" "$@" \
        > "$work/log" 2>&1 &
    engine_job=$!
}

# builds the preload library $1 from the C file $2 when it is missing, older or somebody else's; put in place in one step,
# another render may be loading it
preload_library () {
    local built

    if [ ! -O "$1" ] || [ "$2" -nt "$1" ]; then
        built=$(mktemp "$1.XXXXXX") || return
        gcc -shared -fPIC -o "$built" "$2" -ldl && mv -fT "$built" "$1" || { rm -f "$built"; return 1; }
    fi
}

# the pid of the engine that the headless_render.sh with the pid $1 runs (the engine is a child of its timeout)
rendering_engine () {
    pgrep -P "$(pgrep -P "$1" -x timeout | head -1)" | head -1
}

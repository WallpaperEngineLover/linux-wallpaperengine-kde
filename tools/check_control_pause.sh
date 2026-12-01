#!/usr/bin/env bash
# Checks the control file's pause / play verbs (WE's `-control pause` and `play`): starts the engine headless, writes
# pause=on, pause=off, pause=toggle and play=1 into its control file with SIGUSR1 after each, and requires the log to show
# "Paused: user" and "Resumed" twice each, in that order.
#
# Usage: tools/check_control_pause.sh <binary> <wallpaper dir> [assets dir]
set -euo pipefail

binary=${1:?usage: $0 <binary> <wallpaper dir> [assets dir]}
wallpaper=${2:?usage: $0 <binary> <wallpaper dir> [assets dir]}
assets=${3:-${LWE_ASSETS_DIR:-}}
work=$(mktemp -d)
trap 'kill "$(cat "$work/pid" 2>/dev/null)" 2>/dev/null || true; rm -rf "$work"' EXIT
chmod 700 "$work"

args=(--window 0x0x640x360 --silent --no-audio-processing --control-file "$work/ctl")
[ -n "$assets" ] && args+=(--assets-dir "$assets")

XDG_RUNTIME_DIR=$work XDG_SESSION_TYPE=headless WAYLAND_DISPLAY= DISPLAY= \
    dbus-run-session -- sh -c "echo \$\$ > $work/pid; exec $(printf '%q ' "$binary" "${args[@]}" "$wallpaper")" \
    > "$work/log" 2>&1 &

sleep 14
pid=$(cat "$work/pid")

for line in pause=on pause=off pause=toggle play=1; do
    echo "$line" > "$work/ctl"
    kill -USR1 "$pid"
    sleep 4
done

seen=$(grep -E "^(Paused: user|Resumed)$" "$work/log" | tr '\n' ',')
expected="Paused: user,Resumed,Paused: user,Resumed,"

if [ "$seen" = "$expected" ]; then
    echo "control pause: PASS"
else
    echo "control pause: FAIL, saw $seen"
    exit 1
fi

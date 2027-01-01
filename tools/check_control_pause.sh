#!/usr/bin/env bash
# Checks the control file's pause / play verbs (WE's `-control pause` and `play`): starts the engine headless, writes
# pause=on, pause=off, pause=toggle and play=1 into its control file with SIGUSR1 after each, and requires the log to show
# "Paused: user" and "Resumed" twice each, in that order.
#
# Usage: tools/check_control_pause.sh <binary> <wallpaper dir> [assets dir]
set -euo pipefail
. "$(dirname "$0")/lib/env.sh"

binary=${1:?usage: $0 <binary> <wallpaper dir> [assets dir]}
wallpaper=${2:?usage: $0 <binary> <wallpaper dir> [assets dir]}
assets=${3:-${LWE_ASSETS_DIR:-}}
work=$(mktemp -d)
trap 'kill "$(cat "$work/pid" 2>/dev/null)" 2>/dev/null || true; rm -rf "$work"' EXIT
chmod 700 "$work"

args=(--window 0x0x640x360 --silent --no-audio-processing --control-file "$work/ctl")
[ -n "$assets" ] && args+=(--assets-dir "$assets")

start() {
    launch_headless_engine "$work" "$binary" "${args[@]}" "$@" "$wallpaper"
    sleep 14
    pid=$(cat "$work/pid")
}

expect() {
    seen=$(grep -E "^(Paused: user|Resumed)$" "$work/log" | tr '\n' ',' || true)

    if [ "$seen" != "$2" ]; then
        echo "$1: FAIL, saw $seen"
        exit 1
    fi

    echo "$1: PASS"
}

start

for line in pause=on pause=off pause=toggle play=1; do
    echo "$line" > "$work/ctl"
    kill -USR1 "$pid"
    sleep 4
done

expect "control pause" "Paused: user,Resumed,Paused: user,Resumed,"

kill "$pid"
wait "$engine_job" || true
echo on > "$work/paused"
start --pause-file "$work/paused"
expect "pause file at startup" "Paused: user,"

echo "$wallpaper" > "$work/ctl"
kill -USR1 "$pid"
sleep 8
expect "swap while paused" "Paused: user,Resumed,Paused: user,"

echo off > "$work/paused"
kill -USR2 "$pid"
sleep 2
expect "pause file off" "Paused: user,Resumed,Paused: user,Resumed,"

#!/usr/bin/env bash
# Checks the control file's mute / unmute verbs (WE's `-control mute` and `unmute`): starts the engine headless with
# --volume 64, writes mute=on, volume=32 (taken as what unmute gives back), unmute=1, mute=toggle and mute=toggle into
# its control file with SIGUSR1 after each, and requires the volume the log reports to go 0, 32, 0, 32.
#
# Usage: tools/check_control_mute.sh <binary> <wallpaper dir> [assets dir]
set -euo pipefail

binary=${1:?usage: $0 <binary> <wallpaper dir> [assets dir]}
wallpaper=${2:?usage: $0 <binary> <wallpaper dir> [assets dir]}
assets=${3:-${LWE_ASSETS_DIR:-}}
work=$(mktemp -d)
trap 'kill "$(cat "$work/pid" 2>/dev/null)" 2>/dev/null || true; rm -rf "$work"' EXIT
chmod 700 "$work"

args=(--window 0x0x640x360 --silent --no-audio-processing --volume 64 --control-file "$work/ctl")
[ -n "$assets" ] && args+=(--assets-dir "$assets")

XDG_RUNTIME_DIR=$work XDG_SESSION_TYPE=headless WAYLAND_DISPLAY= DISPLAY= \
    dbus-run-session -- sh -c "echo \$\$ > $work/pid; exec $(printf '%q ' "$binary" "${args[@]}" "$wallpaper")" \
    > "$work/log" 2>&1 &

sleep 14
pid=$(cat "$work/pid")

for line in mute=on volume=32 unmute=1 mute=toggle mute=toggle; do
    echo "$line" > "$work/ctl"
    kill -USR1 "$pid"
    sleep 4
done

seen=$(grep -oE "applied volume [0-9]+ live" "$work/log" | grep -oE "[0-9]+" | tr '\n' ',')
expected="0,32,0,32,"

if [ "$seen" = "$expected" ]; then
    echo "control mute: PASS"
else
    echo "control mute: FAIL, saw $seen"
    exit 1
fi

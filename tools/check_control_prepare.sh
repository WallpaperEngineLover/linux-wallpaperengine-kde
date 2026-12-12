#!/usr/bin/env bash
# Checks prepare=<path> (builds the next wallpaper ahead of time) and the path= line that shows it: starts the engine
# headless on <from>, asks for prepare=<to> with SIGUSR1, waits for the ready file to say "prepared <to>", then sends
# <to> as the path line and requires the log to show the prepared wallpaper switched in with no failure. Prints the
# prepare and commit times.
#
# Usage: tools/check_control_prepare.sh <binary> <from wallpaper dir> <to wallpaper dir> [assets dir]
# PREPARE_AUDIO=1 leaves audio processing on (point PULSE_SERVER at a private sink first) and fails when the capture
# could not connect.
set -euo pipefail
. "$(dirname "$0")/lib/env.sh"

binary=${1:?usage: $0 <binary> <from dir> <to dir> [assets dir]}
from=${2:?usage: $0 <binary> <from dir> <to dir> [assets dir]}
to=${3:?usage: $0 <binary> <from dir> <to dir> [assets dir]}
assets=${4:-${LWE_ASSETS_DIR:-}}
work=$(mktemp -d)
trap 'kill "$(cat "$work/pid" 2>/dev/null)" 2>/dev/null || true; rm -rf "$work"' EXIT
chmod 700 "$work"

args=(--window 0x0x640x360 --silent --control-file "$work/ctl")
[ "${PREPARE_AUDIO:-0}" = 1 ] || args+=(--no-audio-processing)
[ -n "$assets" ] && args+=(--assets-dir "$assets")

launch_headless_engine "$work" "$binary" "${args[@]}" "$from"

for _ in $(seq 60); do [ -s "$work/pid" ] && break; sleep 1; done
for _ in $(seq 60); do grep -q "Hotswap\|Paused\|Resumed\|Loading" "$work/log" 2>/dev/null && break; sleep 1; done
sleep 10
pid=$(cat "$work/pid")

prepare_start=$(date +%s.%N)
echo "prepare=$to" > "$work/ctl"
kill -USR1 "$pid"

for _ in $(seq 120); do [ -s "$work/ctl.ready" ] && break; sleep 0.2; done
prepare_end=$(date +%s.%N)

ready=$(cat "$work/ctl.ready" 2>/dev/null || echo nothing)
if [ "$ready" != "prepared $to" ]; then
    echo "prepare: FAIL, ready file says: $ready"
    exit 1
fi
echo "prepare: PASS in $(echo "$prepare_end - $prepare_start" | bc) s"

commit_start=$(date +%s.%N)
echo "$to" > "$work/ctl"
kill -USR1 "$pid"

for _ in $(seq 120); do grep -Fq "Hotswapping wallpaper to $to" "$work/log" && break; sleep 0.2; done
commit_end=$(date +%s.%N)
sleep 3

if failures=$(grep "Hotswap failed\|Prepare failed" "$work/log"); then
    echo "commit: FAIL"
    echo "$failures"
    exit 1
fi
if ! grep -Fq "Hotswapping wallpaper to $to" "$work/log"; then
    echo "commit: FAIL, no switch in the log"
    exit 1
fi
if ! grep -Fq "Showing the prepared wallpaper on" "$work/log"; then
    echo "commit: FAIL, the switch did not use the prepared wallpaper"
    exit 1
fi
if [ "${PREPARE_AUDIO:-0}" = 1 ] && grep -Fq "Audio processing is disabled" "$work/log"; then
    echo "commit: FAIL, the audio capture could not connect"
    exit 1
fi
[ -n "${CHECK_LOG:-}" ] && cp "$work/log" "$CHECK_LOG"
echo "commit: PASS, switch logged after $(echo "$commit_end - $commit_start" | bc) s"

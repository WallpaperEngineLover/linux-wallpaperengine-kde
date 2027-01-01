#!/bin/bash
# Reads how much video memory one wallpaper holds, from the engine's own amdgpu per-client counters
# (/proc/<pid>/fdinfo drm-memory-vram / drm-memory-gtt), so other programs on the same GPU don't count.
# Renders headlessly through headless_render.sh, waits WARMUP seconds and prints the peak of a few samples in MiB.
#
# Usage: tools/vram_meter.sh <engine binary> <workshop item dir> [WxH] [engine args...]
# Env: WARMUP (default 20), LWE_ASSETS_DIR. LWE_KEEP_TOP_MIP=1 loads the textures whole at render scale 2.
set -euo pipefail

BINARY=$(readlink -f "$1")
ITEM=$2
shift 2
SIZE=1920x1080
if [[ ${1:-} =~ ^[0-9]+x[0-9]+$ ]]; then
    SIZE=$1
    shift
fi
WARMUP=${WARMUP:-20}
OUT=$(mktemp -d)
. "$(dirname "$0")/lib/env.sh"
RUNNER=
trap '[ -n "$RUNNER" ] && kill "$RUNNER" 2>/dev/null; rm -rf "$OUT"' EXIT

ulimit -c 0
HEADLESS_RENDER_KEEP_RUNNING=1 HEADLESS_RENDER_SIZE=$SIZE HEADLESS_RENDER_DELAY=5000 \
    HEADLESS_RENDER_TIMEOUT=$((WARMUP + 20)) \
    "$(dirname "$0")/headless_render.sh" "$BINARY" "$OUT/shot.png" \
    ${LWE_ASSETS_DIR:+--assets-dir "$LWE_ASSETS_DIR"} "$@" "$ITEM" > "$OUT/log" 2>&1 &
RUNNER=$!
sleep "$WARMUP"

PID=$(rendering_engine "$RUNNER" 2>/dev/null || true)
if [ -z "$PID" ]; then
    echo "engine did not start, log:" >&2
    cat "$OUT/log" >&2
    exit 1
fi

memory () {
    cat /proc/"$PID"/fdinfo/* 2>/dev/null |
        awk '/^drm-client-id/ { c = $2 } /^drm-memory-vram:/ { if (!((c, "v") in s)) { s[c, "v"] = 1; v += $2 } }
	     /^drm-memory-gtt:/ { if (!((c, "g") in s)) { s[c, "g"] = 1; g += $2 } }
	     END { printf "%d %d\n", v / 1024, g / 1024 }'
}

peakVram=0
peakGtt=0

for _ in 1 2 3 4 5; do
    read -r vram gtt < <(memory)
    [ "$vram" -gt "$peakVram" ] && peakVram=$vram
    [ "$gtt" -gt "$peakGtt" ] && peakGtt=$gtt
    sleep 1
done

echo "vram ${peakVram} MiB  gtt ${peakGtt} MiB"
kill "$RUNNER" 2>/dev/null || true
wait "$RUNNER" 2>/dev/null || true

#!/bin/bash
# runs the engine on a scene with the dma-buf export and writes one received picture: tools/dmabuf/run_probe.sh <out.ppm> <engine dir> <assets dir> <scene dir> [size WxH]
set -e
out=$(realpath -m "$1"); engine=$(cd "$2" && pwd); assets=$(realpath "$3"); scene=$(realpath "$4"); size=${5:-1280x720}
here=$(cd "$(dirname "$0")" && pwd)
"$here/build.sh" > /dev/null
. "$here/../lib/env.sh"
preload_library /tmp/dbus_noop_shim.so "$here/../dbus_noop_shim.c"
ulimit -c 0
run=$(mktemp -d /tmp/lwe-probe.XXXXXX); chmod 700 "$run"
bus=$(dbus-daemon --session --fork --print-pid --address=unix:path=$run/bus)
trap 'kill $bus 2>/dev/null || true; rm -rf "$run"' EXIT
cd "$engine"
env -i PATH="$PATH" HOME="$HOME" XDG_SESSION_TYPE=headless XDG_RUNTIME_DIR="$run" DBUS_SESSION_BUS_ADDRESS=unix:path=$run/bus \
    DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent-sys PULSE_SERVER=unix:/nonexistent-pulse PIPEWIRE_REMOTE=/nonexistent \
    LD_LIBRARY_PATH="$engine" LD_PRELOAD=/tmp/dbus_noop_shim.so LWE_HEADLESS_CURSOR=0.5,0.5 LWE_HEADLESS_DEVICE="${LWE_HEADLESS_DEVICE:-}" LWE_DMABUF_TILED="${LWE_DMABUF_TILED:-}" \
    timeout 90 "$here/dmabuf_probe" "$out" 30 "$engine/linux-wallpaperengine" --assets-dir "$assets" --window "0x0x$size" \
    --screenshot "$run/live.bmp" --screenshot-delay 1 --screenshot-repeat "$scene" 2>&1 | grep -E "^frame|^frames|cannot|Cannot|dma-buf"

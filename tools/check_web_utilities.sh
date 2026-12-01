#!/bin/bash
# usage: check_web_utilities.sh <binary> [assets dir]
# renders a web page (tests/desktops/fixtures/webutilities) that calls wallpaperGetUtilities () and turns green when isScreensaver () is false and
# isWallpaper () is true; needs the CEF build (headless_render.sh HEADLESS_RENDER_WEB)
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=$(realpath "${1:?binary}")
ASSETS=${2:-${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}}
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cp "$BIN" "$(dirname "$BIN")/lwe-check-web-bin"
trap 'rm -rf "$WORK"; rm -f "$(dirname "$BIN")/lwe-check-web-bin"' EXIT
HEADLESS_RENDER_WEB=1 HEADLESS_RENDER_SIZE=640x360 HEADLESS_RENDER_DELAY=700 HEADLESS_RENDER_TIMEOUT=120 LD_LIBRARY_PATH=$(dirname "$BIN") \
    timeout 150 "$ROOT/tools/headless_render.sh" "$(dirname "$BIN")/lwe-check-web-bin" "$WORK/shot.png" --assets-dir "$ASSETS" --fps 30 --silent \
    --no-audio-processing "$ROOT/tests/desktops/fixtures/webutilities" > "$WORK/log.txt" 2>&1 < /dev/null
pixel=$(python3 -c "
from PIL import Image
print(*Image.open('$WORK/shot.png').convert('RGB').getpixel((320, 180)))" 2>/dev/null)
if [ "$pixel" = "0 255 0" ]; then
    echo "web utilities: PASS"
else
    echo "web utilities: FAIL (centre pixel: ${pixel:-no screenshot})"
    exit 1
fi

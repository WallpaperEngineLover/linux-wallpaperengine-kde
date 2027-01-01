#!/bin/bash
# usage: check_web_hardening.sh <binary> [assets dir]
# renders two web pages: one from the wallpaper's files (tests/desktops/fixtures/webhardening) turns green when navigator.clipboard is gone,
# clipboard-read is denied and it cannot navigate (WE 2.9 blocks it through the request context preferences, sanitized writes stay granted like
# there), one at a web address (fixtures/webaddress, served locally) when it can go on to its next page (WE leaves those the navigation);
# needs the CEF build (headless_render.sh HEADLESS_RENDER_WEB)
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=$(realpath "${1:?binary}")
ASSETS=${2:-${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}}
FIXTURES="$ROOT/tests/desktops/fixtures"
WORK=$(mktemp -d)
COPY="$(dirname "$BIN")/lwe-check-hardening-bin"
server=
trap 'rm -rf "$WORK"; rm -f "$COPY"; [ -n "$server" ] && kill "$server"' EXIT
cp "$BIN" "$COPY"
failed=0

page() {
    HEADLESS_RENDER_WEB=1 HEADLESS_RENDER_SIZE=640x360 HEADLESS_RENDER_DELAY=700 HEADLESS_RENDER_TIMEOUT=120 LD_LIBRARY_PATH=$(dirname "$BIN") \
        timeout 150 "$ROOT/tools/headless_render.sh" "$COPY" "$WORK/$1.png" --assets-dir "$ASSETS" --fps 30 --silent \
        --no-audio-processing "$2" > "$WORK/log.txt" 2>&1 < /dev/null
    grep -h "HARDENING\|WEB ADDRESS\|preference" "$WORK/log.txt"
    pixel=$(python3 -c "
from PIL import Image
print(*Image.open('$WORK/$1.png').convert('RGB').getpixel((320, 180)))" 2>/dev/null)
    if [ "$pixel" = "0 255 0" ]; then
        echo "$1: ok"
    else
        echo "$1: FAIL (centre pixel: ${pixel:-no screenshot})"
        failed=1
    fi
}

page "own page" "$FIXTURES/webhardening"

mkfifo "$WORK/port"
python3 -c "
import functools, http.server, sys
handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=sys.argv[1])
server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), handler)
open(sys.argv[2], 'w').write(str(server.server_port))
server.serve_forever()" "$FIXTURES/webaddress" "$WORK/port" 2> /dev/null &
server=$!
mkdir "$WORK/address"
echo "{\"title\": \"web address\", \"type\": \"web\", \"file\": \"http://127.0.0.1:$(timeout 20 cat "$WORK/port")/index.html\"}" > "$WORK/address/project.json"
page "web address" "$WORK/address"

if [ "$failed" = 0 ]; then
    echo "web hardening: PASS"
else
    echo "web hardening: FAIL"
    exit 1
fi

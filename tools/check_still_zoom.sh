#!/usr/bin/env bash
# A still image (project type 5) zoomed and moved while it runs: zoom= / offset= sent through the control file on frame 3
# have to give the same picture as --zoom / --offset at the start, and zoomed out each --clamp mode has to show its own
# outside: border the corner colour, clamp the stretched edges, repeat the picture tiled.
# Usage: tools/check_still_zoom.sh <engine binary> [assets dir]. Exit code 0 when every check passes. Needs Pillow.
HERE=$(cd "$(dirname "$0")" && pwd)
BINARY=${1:?usage: $0 <engine binary> [assets dir]}
ASSETS=${2:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failed=0

mkdir -p "$work/item"
python3 -I - "$work/item/pic.png" <<'PY'
import sys
from PIL import Image, ImageDraw
image = Image.new('RGB', (800, 450))
draw = ImageDraw.Draw(image)
draw.rectangle((0, 0, 399, 224), fill=(220, 40, 40))
draw.rectangle((400, 0, 799, 224), fill=(40, 200, 40))
draw.rectangle((0, 225, 399, 449), fill=(40, 60, 220))
draw.rectangle((400, 225, 799, 449), fill=(230, 220, 40))
draw.ellipse((370, 195, 430, 255), fill=(255, 255, 255))
image.save(sys.argv[1])
PY
echo '{"file":"pic.png","title":"zoom check"}' > "$work/item/project.json"

render () {
    local name=$1 keys=$2
    shift 2
    tr ';' '\n' <<< "$keys" > "$work/$name.ctl"
    LWE_FIXED_TIMESTEP=0.1 LWE_HOTSWAP_AT_FRAME=3 HEADLESS_RENDER_DELAY=40 HEADLESS_RENDER_SIZE=800x450 \
        "$HERE/headless_render.sh" "$BINARY" "$work/$name.png" --assets-dir "$ASSETS" --silent \
        --control-file "$work/$name.ctl" "$@" "$work/item" > "$work/$name.log" 2>&1 \
        || { echo "FAIL: $name did not render"; tail -3 "$work/$name.log"; failed=1; }
}

pixel () {
    python3 -I -c "from PIL import Image; print(','.join(map(str, Image.open('$work/$1.png').convert('RGB').getpixel(($2, $3)))))"
}

same () {
    python3 -I - "$work/$1.png" "$work/$2.png" <<'PY'
import sys
from PIL import Image, ImageChops
a, b = (Image.open(path).convert('RGB') for path in sys.argv[1:3])
sys.exit(0 if ImageChops.difference(a, b).getbbox() is None else 1)
PY
}

equal () {
    if same "$2" "$3"; then echo "PASS: $1"; else echo "FAIL: $1"; failed=1; fi
}

check () {
    if [ "$2" = "$3" ]; then echo "PASS: $1"; else echo "FAIL: $1 ($2, wanted $3)"; failed=1; fi
}

render base ""
render live-zoom "zoom=2"
render start-zoom "" --zoom 2
render live-offset "zoom=2;offset=0.5,-0.5"
render start-offset "" --zoom 2 --offset 0.5,-0.5
equal "zoom= equals --zoom" live-zoom start-zoom
equal "offset= equals --offset" live-offset start-offset
if same base live-zoom; then echo "FAIL: zoom= changed nothing"; failed=1; fi
if same live-zoom live-offset; then echo "FAIL: offset= changed nothing"; failed=1; fi

for mode in border clamp repeat; do
    render "live-$mode" "zoom=0.5" --clamp "$mode"
    render "start-$mode" "" --clamp "$mode" --zoom 0.5
    equal "zoom out with --clamp $mode equals the start arguments" "live-$mode" "start-$mode"
done

check "border: the corner colour outside" "$(pixel live-border 5 5)" "0,0,0"
check "clamp: the edge stretched outside" "$(pixel live-clamp 5 5)" "220,40,40"
check "repeat: the picture tiled outside (the next tile's middle at the corner)" "$(pixel live-repeat 5 5)" "255,255,255"
check "zoomed out, the middle stays the middle" "$(pixel live-clamp 400 225)" "255,255,255"

exit $failed

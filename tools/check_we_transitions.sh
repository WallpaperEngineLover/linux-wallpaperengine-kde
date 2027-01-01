#!/usr/bin/env bash
# Draws WE's 27 playlist transitions (--transition we-<name>) headlessly on the GPU between two library wallpapers at fixed
# time steps and writes the output at a chosen progress as PNG, plus a montage of all of them next to the old and the new
# wallpaper. The engine dumps the frame (LWE_TRANSITION_DUMP, LWE_TRANSITION_DUMP_AT), screenshots never contain a transition.
# Usage: tools/check_we_transitions.sh <engine binary> <out dir> [progress (0.5)] [effect ids...]
# Needs Pillow and the two wallpapers below in the workshop folder (SKIP otherwise).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BINARY=${1:?engine binary}
OUT=${2:?output dir}
AT=${3:-0.5}
shift 3 2>/dev/null || shift $#
IDS=("$@")
[ ${#IDS[@]} -gt 0 ] || IDS=($(seq 0 26))
ASSETS=${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}
CONTENT=${LWE_WORKSHOP_DIR:-/workspace/SteamLibrary/steamapps/workshop/content/431960}
FROM=${LWE_TRANSITION_FROM:-1120596121} TO=${LWE_TRANSITION_TO:-1111948150}
STEP=0.05 SWAP_FRAME=30 DURATION=1000
FRAME=$(python3 -c "import math; print($SWAP_FRAME + math.ceil((0.1 + $AT * $DURATION / 1000.0) / $STEP) + 2)")
for id in $FROM $TO; do [ -d "$CONTENT/$id" ] || { echo "SKIP: wallpaper $id not in $CONTENT"; exit 0; }; done
mkdir -p "$OUT"
export LWE_FIXED_TIMESTEP=$STEP

render() {  # <out> <frame> <wallpaper> [engine args...]
    local out=$1 frame=$2 id=$3; shift 3
    HEADLESS_RENDER_DELAY=$frame "$HERE/headless_render.sh" "$BINARY" "$out" --assets-dir "$ASSETS" "$@" "$CONTENT/$id" \
        > "$out.log" 2>&1 || { cat "$out.log"; exit 1; }
}

render "$OUT/old.png" $((SWAP_FRAME - 1)) $FROM
render "$OUT/new.png" $((FRAME + 5)) $TO
echo "path=$CONTENT/$TO" > "$OUT/ctl"

for id in "${IDS[@]}"; do
    rm -f "$OUT/effect$id.ppm"
    LWE_TRANSITION_DUMP="$OUT/effect$id.ppm" LWE_TRANSITION_DUMP_AT=$AT LWE_HOTSWAP_AT_FRAME=$SWAP_FRAME \
        render "$OUT/effect$id.png" $((FRAME + 8)) $FROM --control-file "$OUT/ctl" --transition "$([ "$id" = random ] && echo we-random || echo we-$id)" \
        --transition-duration $DURATION
done

python3 -I - "$OUT" "${IDS[@]}" <<'PY'
import sys
from PIL import Image, ImageOps
out, ids = sys.argv[1], sys.argv[2:]
missing = 0
tiles = [("old", Image.open(f"{out}/old.png").convert("RGB")), ("new", Image.open(f"{out}/new.png").convert("RGB"))]
for i in ids:
    try:
        tiles.append((i, ImageOps.flip(Image.open(f"{out}/effect{i}.ppm").convert("RGB"))))
    except FileNotFoundError:
        print(f"no dump for effect {i}")
        missing += 1
w, h = 480, 270
cols = 4
sheet = Image.new("RGB", (cols * w, ((len(tiles) + cols - 1) // cols) * h))
for n, (_, im) in enumerate(tiles):
    sheet.paste(im.resize((w, h)), ((n % cols) * w, (n // cols) * h))
sheet.save(f"{out}/montage.png")
print(f"{out}/montage.png", [name for name, _ in tiles])
sys.exit(1 if missing else 0)
PY

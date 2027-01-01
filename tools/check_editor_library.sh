#!/bin/bash
# Fidelity of the editor's wallpaper pipeline on real wallpapers: each library item is opened (working copy: scene.pkg unpacked), exported again
# as a wallpaper folder with no edits, and the engine renders the original and the export deterministically (fixed timestep and clock); the two
# pictures have to be identical (a few scene wallpapers show sparse pixel noise from run to run, 3759507080 and 3708206626: under 0.2 mean
# difference and a handful of pixels off by more than 6 levels, so equal means a mean difference under 0.5 and under 0.1 % of the pixels off by 16).
#
# usage: tools/check_editor_library.sh <lwe-editor> <linux-wallpaperengine> <assets folder> <workshop content folder> [count] [first item index]
set -u
ulimit -c 0

editor=${1:?usage: check_editor_library.sh <lwe-editor> <engine> <assets> <workshop content folder> [count] [first]}
engine=${2:?}
assets=${3:?}
workshop=${4:?}
count=${5:-20}
first=${6:-0}
work=$(mktemp -d)
here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib/env.sh"

trap 'rm -rf "$work"' EXIT

similar () {
    python3 - "$1" "$2" <<'PY'
import sys
import numpy as np
from PIL import Image
a, b = (np.asarray(Image.open(p).convert('RGB')).astype(np.int16) for p in sys.argv[1:3])
if a.shape != b.shape:
    sys.exit(1)
d = np.abs(a - b).max(axis = 2)
sys.exit(0 if np.abs(a - b).mean() < 0.5 and (d > 16).mean() < 0.001 else 1)
PY
}

render () {
    LWE_FIXED_TIMESTEP=0.0166667 LWE_FIXED_CLOCK=1700000000 HEADLESS_RENDER_DELAY=60 HEADLESS_RENDER_TIMEOUT=90 HEADLESS_RENDER_SIZE=640x360 \
	"$here/headless_render.sh" "$engine" "$2" --assets-dir "$assets" "$1" > /dev/null 2>&1
}

ids=$(offscreen_qt LWE_WORKSHOP_DIR="$workshop" "$editor" --list-library | awk -F'\t' '$3 == "editable" { print $1 }' | tail -n +$((first + 1)) | head -n "$count")
checked=0
same=0

for id in $ids; do
    [ -f "$workshop/$id/scene.pkg" ] || continue
    rm -rf "$work/ws" "$work/out"
    if ! offscreen_qt "$editor" "$workshop/$id" --workspace "$work/ws" --export "$work/out" 2> "$work/err.txt"; then
	echo "$id export failed: $(head -c 120 "$work/err.txt")"
	checked=$((checked + 1))
	continue
    fi
    render "$workshop/$id" "$work/a.png"
    render "$work/out" "$work/b.png"
    checked=$((checked + 1))
    if [ -s "$work/a.png" ] && similar "$work/a.png" "$work/b.png"; then
	same=$((same + 1))
    else
	echo "$id renders differ (or no picture)"
    fi
done

echo "wallpaper pipeline: $same of $checked identical"
[ "$checked" -gt 0 ] && [ "$same" -eq "$checked" ]

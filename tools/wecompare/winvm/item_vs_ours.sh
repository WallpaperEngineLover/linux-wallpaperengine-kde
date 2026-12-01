#!/bin/bash
# item_vs_ours.sh <out dir> <workshop id>...  - live WE on the Windows VM (winvm.sh start) next to this engine for installed scene items
# unpacks <id>/scene.pkg into <out dir>/scene/<id> (with project.json), shows it in the VM with scene_shot.sh (WE_WAIT seconds, default 40),
# renders ours at the VM window's size (RENDER_SIZE 1284x781, DELAY frames at 30 fps, default 600) and writes <out dir>/<id>_side.png
# (VM left, ours right) and prints the mean absolute difference. Items that use the workshop folder's other items or assets of the WE
# install need those in the VM too: this only copies the item itself.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$(cd "$HERE/../../.." && pwd)
W=${LWE_WORKSHOP_DIR:-/workspace/SteamLibrary/steamapps/workshop/content/431960}
OUT=$(mkdir -p "$1" && cd "$1" && pwd); shift
for id in "$@"; do
    mkdir -p "$OUT/scene/$id"
    python3 -I "$SRC/tools/unpack_pkg.py" "$W/$id/scene.pkg" "$OUT/scene/$id" >/dev/null
    cp "$W/$id/project.json" "$OUT/scene/$id/"
    "$HERE/scene_shot.sh" "$OUT/scene/$id" "$OUT/${id}_vm.png" "${WE_WAIT:-40}"
    RENDER_SIZE=${RENDER_SIZE:-1284x781} DELAY=${DELAY:-600} JOBS=1 "$HERE/../render_ours.sh" "$OUT/ours" "$id" | tail -1
    python3 -I - "$OUT" "$id" <<'EOF'
import sys
import numpy as np
from PIL import Image
out, id_ = sys.argv[1:3]
vm = Image.open('%s/%s_vm.png' % (out, id_)).convert('RGB')
ours = Image.open('%s/ours/%s.png' % (out, id_)).convert('RGB')
w, h = min(vm.width, ours.width), min(vm.height, ours.height)
vm, ours = vm.crop((0, 0, w, h)), ours.crop((0, 0, w, h))
diff = np.abs(np.asarray(vm, np.float32) - np.asarray(ours, np.float32)).mean()
side = Image.new('RGB', (2 * w + 8, h), (255, 0, 255))
side.paste(vm, (0, 0))
side.paste(ours, (w + 8, 0))
side.save('%s/%s_side.png' % (out, id_))
print('%s mean abs diff %.1f (vm %s, ours %s)' % (id_, diff, vm.size, ours.size))
EOF
done

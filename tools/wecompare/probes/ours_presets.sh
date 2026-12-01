#!/bin/bash
# this engine on the preset_layers.py items: a private Steam tree (HOME) whose config.json holds the saved presets and one
# playlist per case, so the engine's own config reading is what is checked. The real install's config is never touched.
# usage: ours_presets.sh <items root made by preset_layers.py make> <out dir>
ROOT=$(realpath "${1:?usage: ours_presets.sh <items root> <out dir>}"); OUT=${2:?usage: ours_presets.sh <items root> <out dir>}; mkdir -p "$OUT"
HERE=$(cd "$(dirname "$0")" && pwd); SRC=$(cd "$HERE/../../.." && pwd)
A=${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}
LWE=${LWE:-$SRC/build/output}
H=$OUT/home; rm -rf "$H"
APP=$H/.local/share/Steam/steamapps/common/wallpaper_engine
mkdir -p "$APP" "$H/.local/share/Steam/steamapps/workshop/content/431960"
ln -s "$A" "$APP/assets"
python3 - "$ROOT" "$APP/config.json" "$HERE" <<'PY'
import json, sys
sys.path.insert(0, sys.argv[3])
import preset_layers as p
root = sys.argv[1]
files = {'base': '%s/%s/project.json' % (root, p.BASE), 'preset': '%s/%s/project.json' % (root, p.PRESET),
         'adjust': '%s/%s/project.json' % (root, p.ADJUST)}
cases = [('base', 'nested'), ('preset', 'nested'), ('preset', 'flat'), ('preset', 'keep'), ('preset', 'explicit'),
         ('adjust', 'none'), ('adjust', 'adjkeep'), ('adjust', 'adjreset')]
wpresets = {f: {"presets": p.entries()} for f in files.values()}
playlists = [{"name": 'case_%s_%s' % c, "items": [dict({"file": files[c[0]]}, **({} if c[1] == 'none' else {"preset": c[1]}))],
              "settings": {"mode": "never"}} for c in cases]
json.dump({"steamuser": {"general": {"wpresets": wpresets, "playlists": playlists}}}, open(sys.argv[2], 'w'))
PY
cp -f "$LWE/linux-wallpaperengine" "$LWE/lwe-regress-bin"
for c in base_nested preset_nested preset_flat preset_keep preset_explicit adjust_none adjust_adjkeep adjust_adjreset; do
  HOME=$H HEADLESS_RENDER_SIZE=1920x1058 HEADLESS_RENDER_DELAY=40 HEADLESS_RENDER_TIMEOUT=90 LD_LIBRARY_PATH=$LWE \
    PULSE_SERVER=unix:/nonexistent-pulse PIPEWIRE_REMOTE=/nonexistent-pipewire \
    "$SRC/tools/headless_render.sh" "$LWE/lwe-regress-bin" "$OUT/$c.png" --assets-dir "$A" --fps 30 --silent --playlist "case_$c" \
    > "$OUT/$c.log" 2>&1 < /dev/null
  printf '%-18s' "$c"; python3 "$HERE/preset_layers.py" read "$OUT/$c.png"
done

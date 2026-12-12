#!/bin/bash
# transitions_vs_ours.sh <work dir> <id>...  - WE's playlist transitions on real Windows next to ours (the VM must run, winvm.sh start)
# Makes two plain scenes (a: white band, red / green halves, black disc; b: blue, yellow quarter, white square) with
# lwe-editor-tool, puts a playlist t<id> per id into the VM's config.json (both items, timer 1 minute, transition <id>,
# transitiontime 3000; the original config is copied to config.json.before_transitions and put back at the end), and per id
# starts a fresh WE on it (-control openPlaylist, desktop mode; the UI window is closed as soon as it shows), so the switch
# plays about a minute later while screen_sampler.py takes the screen every 0.2 s for 85 s (<work dir>/vm/t<id>). Then
# tools/check_we_transitions.sh draws ours in both directions at 25 / 50 / 75 % (1280x800, the VM's screen) and
# transition_compare.py writes <work dir>/compare.png. The ids false, true and none (any order) run the playlists with that
# JSON value as settings.transition, only the VM side (the sampler's frames in <work dir>/vm/t<name>), ours has no picture for them. -control nextWallpaper did not switch the playlist in the VM, hence the
# timer. HEAVY_B="<effect names>" gives scene b seven layers with those effects (a slow load), HEAVY_BOTH=1 does the same for scene a. A new scene without a "bloom" key is bloomed by WE (its default is on), lwe-editor-tool writes the key since 2026-11-25.
# MOVE_A=1 adds a magenta square to scene a that a script sweeps left and right, SLOW_B_MS=<ms> gives scene b an init
# script that blocks that long (a long load): whether the old scene keeps moving while the new one loads. FREEZE_TEST=1
# does both to both scenes (SLOW_MS, default 8000), whichever item the playlist starts on; SAMPLE_SECONDS (default 85)
# is the sampler's window, a slow load needs about 150.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$(cd "$HERE/../../.." && pwd)
WINVM=${WINVM:-$HOME/.local/share/winvm}
LWE=${LWE:-$SRC/build/output}
ASSETS=${LWE_ASSETS_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets}
WORK=$(mkdir -p "$1" && cd "$1" && pwd); shift
IDS=("$@")
[ ${#IDS[@]} -gt 0 ] || IDS=($(seq 0 26))
vm() { timeout "${2:-60}" "$HERE/winvm.sh" run -c "$1" 2>/dev/null; }

mkdir -p "$WORK/scenes" "$WORK/content" "$WORK/vm"
python3 -I - "$WORK/scenes" <<'EOF'
import sys
from PIL import Image, ImageDraw
out = sys.argv[1]
a = Image.new('RGB', (1920, 1080), (220, 40, 40)); d = ImageDraw.Draw(a)
d.rectangle((960, 0, 1919, 1079), fill=(40, 180, 60)); d.rectangle((0, 0, 1919, 200), fill=(240, 240, 240))
d.ellipse((800, 450, 1120, 770), fill=(20, 20, 20)); a.save(out + '/a.png')
b = Image.new('RGB', (1920, 1080), (40, 60, 200)); d = ImageDraw.Draw(b)
d.rectangle((0, 0, 959, 539), fill=(240, 220, 40)); d.rectangle((1500, 700, 1800, 1000), fill=(250, 250, 250)); b.save(out + '/b.png')
Image.new('RGB', (160, 160), (250, 0, 250)).save(out + '/mark.png')
EOF
for s in a b; do
    rm -rf "$WORK/scenes/trans_$s"
    "$LWE/lwe-editor-tool" new "$WORK/scenes/trans_$s" "transition $s" 1920 1080 > /dev/null || exit 1
    "$LWE/lwe-editor-tool" add-image "$WORK/scenes/trans_$s" "$WORK/scenes/$s.png" pic > /dev/null || exit 1
    if [ -n "${HEAVY_B:-}" ] && { [ "$s" = b ] || [ -n "${HEAVY_BOTH:-}" ]; }; then
        for n in 1 2 3 4 5 6; do
            "$LWE/lwe-editor-tool" add-image "$WORK/scenes/trans_$s" "$WORK/scenes/$s.png" "heavy$n" > /dev/null || exit 1
        done
        for obj in $(python3 -I -c "import json, sys; print(*[o['id'] for o in json.load(open(sys.argv[1]))['objects']])" "$WORK/scenes/trans_$s/scene.json"); do
            for fx in $HEAVY_B; do "$LWE/lwe-editor-tool" add-effect "$WORK/scenes/trans_$s" $obj $fx "$ASSETS" > /dev/null || exit 1; done
        done
    fi
    mover=; slow=0
    { [ "$s" = a ] && [ -n "${MOVE_A:-}" ]; } || [ -n "${FREEZE_TEST:-}" ] && mover=1
    [ "$s" = b ] && slow=${SLOW_B_MS:-0}
    [ -n "${FREEZE_TEST:-}" ] && slow=${SLOW_MS:-8000}
    if [ -n "$mover" ] || [ "$slow" != 0 ]; then
        [ -n "$mover" ] && "$LWE/lwe-editor-tool" add-image "$WORK/scenes/trans_$s" "$WORK/scenes/mark.png" mover > /dev/null
        python3 -I - "$WORK/scenes/trans_$s/scene.json" "${mover:-0}" "$slow" <<'PYEOF'
import json, sys
path, mover, slow = sys.argv[1], sys.argv[2] == '1', int(sys.argv[3])
scene = json.load(open(path))
if mover:
    obj = next(o for o in scene['objects'] if o.get('name') == 'mover')
    obj['origin'] = {'value': obj.get('origin', '960 540 0'), 'script': "'use strict';\nexport function update(value) {\n"
                     "\tvalue.x = 960 + 700 * Math.sin(engine.runtime * 0.8);\n\tvalue.y = 540;\n\treturn value;\n}\n",
                     'scriptproperties': {}}
if slow:
    obj = scene['objects'][0]
    obj['origin'] = {'value': obj.get('origin', '960 540 0'), 'script': "'use strict';\nexport function init(value) {\n"
                     "\tconst start = Date.now();\n\twhile (Date.now() - start < %d) {}\n\treturn value;\n}\n" % slow,
                     'scriptproperties': {}}
json.dump(scene, open(path, 'w'), indent='\t')
PYEOF
    fi
    ln -sfn "$WORK/scenes/trans_$s" "$WORK/content/trans_$s"
    rm -rf "$WINVM/share/trans_$s"; cp -r "$WORK/scenes/trans_$s" "$WINVM/share/trans_$s"
    vm "robocopy \\\\10.0.2.4\\qemu\\trans_$s C:\\winvm\\tests\\trans_$s /E /NFL /NDL /NJH /NJS | Out-Null" 120
done

vm "Stop-Process -Name wallpaper64,wallpaperui -Force -ErrorAction SilentlyContinue; if (-not (Test-Path C:\\winvm\\we28\\config.json.before_transitions)) { Copy-Item C:\\winvm\\we28\\config.json C:\\winvm\\we28\\config.json.before_transitions }; Copy-Item C:\\winvm\\we28\\config.json.before_transitions \\\\10.0.2.4\\qemu\\transitions_config.json -Force" > /dev/null
python3 -I - "$WINVM/share/transitions_config.json" <<'EOF'
import json, sys
path = sys.argv[1]
config = json.load(open(path, encoding='utf-8-sig'))
items = ['C:/winvm/tests/trans_a/scene.json', 'C:/winvm/tests/trans_b/scene.json']
playlists = [{'name': 't%d' % i, 'items': items, 'settings': {'delay': 1, 'mode': 'timer', 'order': 'sequential',
              'transition': str(i), 'transitiontime': 3000, 'updateonpause': False, 'videosequence': False}} for i in range(27)]
for name, value in (('false', False), ('true', True), ('none', 'none')):
    playlists.append({'name': 't' + name, 'items': items, 'settings': {'delay': 1, 'mode': 'timer', 'order': 'sequential',
                      'transition': value, 'transitiontime': 3000, 'updateonpause': False, 'videosequence': False}})
for user, value in config.items():
    if isinstance(value, dict) and not user.startswith('?'):
        value.setdefault('general', {})['playlists'] = playlists
json.dump(config, open(path, 'w', encoding='utf-8'), indent='\t')
EOF
vm "Copy-Item \\\\10.0.2.4\\qemu\\transitions_config.json C:\\winvm\\we28\\config.json -Force" > /dev/null

for id in "${IDS[@]}"; do
    # a killed WE leaves faultyShutdown 1 and the next start stops at the Safe Start dialog
    vm "Stop-Process -Name wallpaper64,wallpaperui -Force -ErrorAction SilentlyContinue; Set-ItemProperty HKCU:\\Software\\WallpaperEngine faultyShutdown 0" > /dev/null
    timeout 60 "$HERE/winvm.sh" launch 'C:\winvm\we28\wallpaper64.exe' "-control openPlaylist -playlist t$id -monitor 0" > /dev/null 2>&1
    python3 -I "$HERE/screen_sampler.py" "$WORK/vm/t$id" "${SAMPLE_SECONDS:-85}" 0.2 > "$WORK/vm/t$id.log" 2>&1 &
    sampler=$!
    for i in $(seq 1 20); do
        vm "if (Get-Process wallpaperui -ErrorAction SilentlyContinue) { Start-Sleep 2; Stop-Process -Name wallpaperui -Force; 'closed' }" 30 | grep -q closed && break
        sleep 1
    done
    wait $sampler
    echo "t$id $(cat "$WORK/vm/t$id.log")"
done

vm "Stop-Process -Name wallpaper64,wallpaperui -Force -ErrorAction SilentlyContinue; Copy-Item C:\\winvm\\we28\\config.json.before_transitions C:\\winvm\\we28\\config.json -Force; Remove-Item -Recurse -Force C:\\winvm\\tests\\trans_a,C:\\winvm\\tests\\trans_b -ErrorAction SilentlyContinue" > /dev/null
rm -rf "$WINVM/share/trans_a" "$WINVM/share/trans_b" "$WINVM/share/transitions_config.json"

NUMERIC=()
for id in "${IDS[@]}"; do [[ $id =~ ^[0-9]+$ ]] && NUMERIC+=($id); done
[ ${#NUMERIC[@]} -gt 0 ] || exit 0
IDS=("${NUMERIC[@]}")
for p in 0.25 0.5 0.75; do
    for order in ab ba; do
        from=trans_${order:0:1} to=trans_${order:1:1}
        LWE_WORKSHOP_DIR="$WORK/content" LWE_TRANSITION_FROM=$from LWE_TRANSITION_TO=$to HEADLESS_RENDER_SIZE=1280x800 \
            LWE_ASSETS_DIR="$ASSETS" "$SRC/tools/check_we_transitions.sh" "$LWE/linux-wallpaperengine" "$WORK/ours_${order}_$p" $p "${IDS[@]}" > /dev/null 2>&1
    done
done
python3 -I "$HERE/transition_compare.py" "$WORK" "$WORK/compare.png" "${IDS[@]}"

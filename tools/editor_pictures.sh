#!/bin/bash
# Takes the editor's pictures offscreen (never on a real display) into one folder: the main window with every left and bottom
# tab, with layers of every kind selected, the Add Asset / Add Effect windows, the layer menu, and the Welcome, New, Import Image, mask,
# particle, Puppet Warp, foreground separation, user property, texture and Project Settings windows. No engine is given, so there is no live preview and two runs of the same build give
# identical files: run it before and after a change of the widget builders and compare the folders with
# tools/compare_pictures.py (a changed picture names the pane that moved).
# usage: tools/editor_pictures.sh <lwe-editor> <lwe-editor-tool> <out dir>     (LWE_ASSETS_DIR for the asset windows)
set -e

. "$(dirname "$0")/lib/env.sh"
ulimit -c 0

editor=$(realpath "${1:?usage: editor_pictures.sh <lwe-editor> <lwe-editor-tool> <out dir>}")
tool=$(realpath "${2:?}")
out=${3:?}
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

run () {
    offscreen_qt XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" \
        XDG_CACHE_HOME="$work/cache" "$editor" --size 1600x900 "$@" > /dev/null 2>&1 || { echo "failed: $*"; failed=1; }
}

failed=0

python3 - "$work/picture.png" <<'PY'
import sys
from PIL import Image, ImageDraw
image = Image.new ('RGBA', (256, 192), (0, 0, 0, 0))
draw = ImageDraw.Draw (image)
draw.ellipse ((20, 20, 236, 172), fill=(220, 90, 40, 255))
draw.rectangle ((100, 60, 156, 130), fill=(40, 90, 220, 255))
image.save (sys.argv[1])
PY

"$tool" new "$work/project" Pictures 1920 1080 > /dev/null
ids=()
for line in \
    "add-image $work/project $work/picture.png Photo" \
    "add-solid $work/project Solid 400 300 960 540" \
    "add-light $work/project lpoint 700 400 100" \
    "add-light $work/project lspot 500 400 100" \
    "add-text $work/project Hello 960 300"; do
    # shellcheck disable=SC2086
    id=$("$tool" $line | sed -n 's/^layer \([0-9]*\)$/\1/p;s/^object \([0-9]*\)$/\1/p' | tail -1)
    ids+=("${id:-0}")
done

for select in "${ids[@]}"; do
    for left in 0 1 2 3; do
        run "$work/project" --select "$select" --left-tab $left --grab "$out/main_select${select}_left${left}.png"
    done
    for bottom in 0 1 2; do
        run "$work/project" --select "$select" --bottom-tab $bottom --grab "$out/main_select${select}_bottom${bottom}.png"
    done
done

# scenes of the library whose layers the project above has none of (sound, particle, camera ...): LWE_PICTURE_SCENES="<unpacked
# scene folder>:<object id> ...", the right pane (the Properties of that layer) is what changes with the form builders
for entry in ${LWE_PICTURE_SCENES:-}; do
    folder=${entry%:*}
    object=${entry##*:}
    name=$(basename "$folder")_$object
    run "$folder" --select "$object" --grab "$out/scene_${name}.png"
    run "$folder" --select "$object" --left-tab 1 --grab "$out/scene_${name}_left1.png"
done

run "$work/project" --select-all --grab "$out/main_all.png"
run --welcome-picture "$out/welcome.png"
run --new-picture "$out/new.png"
run --import-image-picture "$out/import_image.png"
run --mask-picture "$out/mask.png"
run --particle-picture "$out/particle.png"
run --warp-picture "$out/puppet_warp.png"
run --separation-picture "$out/separation.png"
run "$work/project" --texture-picture "$out/texture.png"
run "$work/project" --project-settings-picture "$out/project_settings.png"
run --user-property-picture "$out/user_property.png"
run "$work/project" --layer-menu-picture "$out/layer_menu.png"
run "$work/project" --add-asset-picture "$out/add_asset.png"
run "$work/project" --add-asset-picture "$out/add_asset_gallery.png" --gallery
run "$work/project" --add-asset-picture "$out/add_effect.png" --effects
ls "$out"/*.png | wc -l
exit $failed

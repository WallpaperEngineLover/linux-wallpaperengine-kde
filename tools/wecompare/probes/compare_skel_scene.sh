#!/bin/bash
# compare_skel_scene.sh <fbx> [flags]: the original's Assimp (assimp_oracle.exe under Wine, resourcecompiler64's flags and properties) and our
# port (lwe-editor-tool fbxscene) on one FBX file, bones / node tree / animations as text, diffed. Needs the WineHQ 11.0 rig.
HERE=$(cd "$(dirname "$0")" && pwd)
export WE_PREFIX=${WE_PREFIX:-$HOME/.local/share/we_live/wineprefix11} WE_WINE=${WE_WINE:-$HOME/.local/share/wine11/opt/wine-stable/bin/wine}
FBX=$1
T=$(mktemp -d)
"$HERE/assimp/run_oracle.sh" "$FBX" ${2:-2629A4B} 2>/dev/null | tr -d '\r' | grep -v '^v \|^f ' > "$T/oracle.txt"
"$HERE/../../../build/output/lwe-editor-tool" fbxscene "$FBX" > "$T/ours.txt"
if diff "$T/oracle.txt" "$T/ours.txt" > "$T/diff.txt"; then echo "scene identical ($(wc -l < "$T/ours.txt") lines)"; else echo "scene DIFFERS"; head -${DIFF_LINES:-30} "$T/diff.txt"; fi
rm -rf "$T"

#!/bin/bash
# skin_case.sh <image name in C:\winvm\in without .png> <x,y>... : drives the real wallpaper editor (open and maximised, the
# New dialog reachable through File > New) through a new puppet: Create Wallpaper from the picture, Edit Puppet Warp,
# geometry Confirm, skeleton clicks at the given layer coordinates (units from the layer centre, y up; the preview is
# centred on the layer at 1.383 px per unit for a 512 wide picture, found from the saved bone origins), Confirm, save, and
# (the tokens @root presses Set Root Bone, @remove Remove Selected Bones (and clicks a possible confirm button), @esc the Escape key, a click on an earlier bone selects it)
# copies the project's models/<name>_puppet.json and .mdl to $OUT (default ~/.claude/lwe_skinweights_oracle/<name>).
NAME=$1; shift
H=/workspace/linux-wallpaperengine-kde/tools/wecompare/winvm
V=$H/winvm.sh
VM=$HOME/.claude/lwe_editor_clone/vm.sh
OUT=${OUT:-$HOME/.claude/lwe_skinweights_oracle/$NAME}
export WINVM_CPUS=${WINVM_CPUS:-4} WINVM_MEM=${WINVM_MEM:-6G}
SCALE=1.3829
$VM click 26 39 1.5
$VM click 61 71 4
$VM click 490 181 4
$VM type "C:\\winvm\\in\\$NAME.png"
$VM key ret 8
$VM click 764 524 10
$VM move 1120 450 1
$V wheel down 10 2
sleep 2
$VM click 1120 383 8
$VM click 1120 232 8
$VM click 1125 188 6
$VM click 1120 332 6
for p in "$@"; do
    if [ "$p" = "@root" ]; then $VM click 1125 313 2; continue; fi
    if [ "$p" = "@esc" ]; then $VM key esc 1; continue; fi
    if [ "$p" = "@remove" ]; then $VM click 1125 277 2; $VM click 764 280 2; continue; fi
    X=${p%,*}; Y=${p#*,}
    PX=$(python3 -c "print(round(615 + $X * $SCALE))"); PY=$(python3 -c "print(round(350 - $Y * $SCALE))")
    $VM click $PX $PY 2
done
$VM shot skin_${NAME}_bones
$VM click 1125 188 6
$VM key ctrl-s 4
$VM shot skin_${NAME}_done
mkdir -p $OUT ~/.local/share/winvm/share/out2
$V run -c "Copy-Item C:\\winvm\\we28\\projects\\myprojects\\$NAME\\models\\${NAME}_puppet.json,C:\\winvm\\we28\\projects\\myprojects\\$NAME\\models\\${NAME}_puppet.mdl \\\\10.0.2.4\\qemu\\out2\\ -Force" 60
cp ~/.local/share/winvm/share/out2/${NAME}_puppet.* $OUT/ && cp ~/.local/share/winvm/share/in/$NAME.png $OUT/
ls -la $OUT

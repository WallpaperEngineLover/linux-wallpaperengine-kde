#!/bin/bash
# ikvar.sh <name>: copies share/tbr_puppet_<name>.json into the VM project, reopens tbr, Skeleton > Confirm, saves, fetches
N=$1
V=~/.claude/lwe_editor_clone/vm.sh
W=/workspace/linux-wallpaperengine-kde/tools/wecompare/winvm/winvm.sh
$W run -c "\$p='C:\\winvm\\we28\\projects\\myprojects\\tbr\\models'; Copy-Item \\\\10.0.2.4\\qemu\\tbr_puppet_$N.json \$p\\tbr_puppet.json -Force; 'copied'" 60
$V click 157 58 2; $V click 220 146 2; $V click 500 180 20
$V click 157 58 2; $V click 220 146 2; $V click 500 180 25
$V click 190 182 4; $V move 930 300 1; $V wheel up 40 2; $V wheel 25 6 2; $V click 990 511 10; $V click 990 451 8; $V click 995 207 6; $V click 990 351 8; $V click 995 207 6; $V key ctrl-s 4
$W run -c "Copy-Item C:\\winvm\\we28\\projects\\myprojects\\tbr\\models\\tbr_puppet.json \\\\10.0.2.4\\qemu\\tbr_puppet_out_$N.json -Force; 'fetched'" 60

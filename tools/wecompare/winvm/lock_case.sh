#!/bin/bash
# lock_case.sh <recent list y> <project name>: in the open, maximised editor opens the project through File > Open Recent (the entry at the given
# y of the list, x 365), Edit Puppet Warp, Geometry Edit, Lock Geometry for Vertex Editing (OK), Confirm, Ctrl+S and copies the project's
# models/<name>_puppet.json and .mdl to $SKIN_CASES/<name>_locked/
Y=$1; NAME=$2
V=$(dirname "$0")/winvm.sh
VM=${VM_HELPER:?set VM_HELPER to the script that drives the VM}
export WINVM_CPUS=${WINVM_CPUS:-4} WINVM_MEM=${WINVM_MEM:-6G}
OUT=${SKIN_CASES:?set SKIN_CASES to the folder for the cases}/${NAME}_locked
$VM click 26 39 1.5; $VM click 88 127 1.5; $VM click 365 $Y 10
$VM move 1120 450 1; $V wheel down 10 2; sleep 2
$VM click 1120 383 8; $VM click 1120 232 6; $VM click 1125 558 3; $VM click 764 304 5
$VM click 1125 188 5; $VM key ctrl-s 4
mkdir -p $OUT ~/.local/share/winvm/share/out2
$V run -c "Copy-Item C:\\winvm\\we28\\projects\\myprojects\\$NAME\\models\\${NAME}_puppet.json,C:\\winvm\\we28\\projects\\myprojects\\$NAME\\models\\${NAME}_puppet.mdl \\\\10.0.2.4\\qemu\\out2\\ -Force" 60
cp ~/.local/share/winvm/share/out2/${NAME}_puppet.* $OUT/
ls $OUT

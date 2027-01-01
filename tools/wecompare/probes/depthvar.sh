#!/bin/bash
# depthvar.sh <name> <type button x> <type button y>: one click of the real editor's Paint Depth brush in the Windows VM on the
# puppet file share/tbr_puppet_<name>.json (copied into the tbr project), the result in share/tbr_puppet_out_<name>.json
# usage: depthvar.sh seed 269 268     (Raise 190,268  Lower 269,268  Flatten 195,300  Smudge 283,300  Smooth 197,332)
N=$1
V=${VM_HELPER:?set VM_HELPER to the script that drives the VM}
W=$(dirname "$0")/../winvm/winvm.sh
$W run -c "\$p='C:\\winvm\\we28\\projects\\myprojects\\tbr\\models'; Copy-Item \\\\10.0.2.4\\qemu\\tbr_puppet_$N.json \$p\\tbr_puppet.json -Force; 'copied'" 60
$V click 157 58 2; $V click 220 146 2; $V click 500 180 20
$V click 157 58 2; $V click 220 146 2; $V click 500 180 25
$V click 190 182 4; $V move 930 300 1; $V wheel up 40 2; $V wheel 25 6 2; $V click 990 511 10; $V click 990 251 10
$V click 990 529 8; $V click $2 $3 2; $V click 615 365 3; $V click 207 170 6; $V click 990 207 8; $V key ctrl-s 4
$W run -c "Copy-Item C:\\winvm\\we28\\projects\\myprojects\\tbr\\models\\tbr_puppet.json \\\\10.0.2.4\\qemu\\tbr_puppet_out_$N.json -Force; 'fetched'" 60

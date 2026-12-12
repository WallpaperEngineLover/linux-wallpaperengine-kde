#!/bin/bash
# libnode_scan.sh <vm>: every engine library in the guest and where its libnode comes from; ok = the bundled lib/, system = a
# native build on the system libnode, MIXED = a bundle loading the system one (crashes before main), MISSING = none found.
# Boots the VM if it is off and powers it off again. All VMs: ls ~/.local/share/linuxvm/vms | xargs -P 3 -I{} libnode_scan.sh {}
cd "$(dirname "$0")" || exit 1
vm=$1
was_up=0
ps -eo args | grep -q "[q]emu.*vms/$vm/" && was_up=1
[ $was_up = 1 ] || timeout 600 ./linuxvm.sh start "$vm" >/dev/null 2>&1
for _ in $(seq 60); do timeout 20 ./linuxvm.sh ssh "$vm" true </dev/null >/dev/null 2>&1 && break; sleep 5; done
out=$(timeout 180 ./linuxvm.sh ssh "$vm" 'for f in $(find ~ /opt /usr/lib /usr/lib64 /usr/local -name "liblinux-wallpaperengine-lib.so" -not -path "*/flatpak/*" -not -path "*build-dir*" -not -path "*/fpbuild/*" 2>/dev/null); do d=$(cd $(dirname $f) && pwd -P); r=$(cd $d && ldd ./liblinux-wallpaperengine-lib.so 2>/dev/null | grep libnode); case "$r" in *"not found"*) s=MISSING;; *"=> $d/"*) s=ok;; "") s=nolibnode;; *) s=system; ls $d/lib/libnode.so.* >/dev/null 2>&1 && s=MIXED;; esac; echo "$s $f :$r"; done; echo scanned' </dev/null 2>&1)
echo "$out" | sed "s|^|$vm: |"
if [ $was_up = 0 ]; then
    timeout 120 ./linuxvm.sh stop "$vm" >/dev/null 2>&1
    for _ in $(seq 30); do ps -eo args | grep -q "[q]emu.*vms/$vm/" || break; sleep 2; done
    ps -eo args | grep -q "[q]emu.*vms/$vm/" && ./linuxvm.sh kill "$vm" >/dev/null 2>&1
fi

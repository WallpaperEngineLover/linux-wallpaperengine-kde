#!/bin/bash
# update_golden_extension.sh <vm>... - puts the repo's GNOME Shell extension (extension.js and metadata.json, the version
# we_manager compares) onto the golden disk of GNOME VMs: boots a fresh overlay, writes the files, lists the extension in
# org.gnome.shell enabled-extensions if it is not there (the shell loads it at the next login), powers off and commits the
# overlay into golden.qcow2 (the UEFI vars are copied as well). Nothing is committed when one of the steps fails.
# GNOME 46-48 also need linux-wallpaperengine-gnome-helper in the extension folder: it is copied when LWE_EXTENSION_DIR has
# one (the folder of a build or tarball), a golden without it and without a given one is refused.
HERE=$(cd "$(dirname "$0")" && pwd)
extdir=${LWE_EXTENSION_DIR:-$HERE/../../gnome-shell-extension/linux-wallpaperengine@wallpaperenginelover.github.io}
uuid=linux-wallpaperengine@wallpaperenginelover.github.io
helper=linux-wallpaperengine-gnome-helper
lv() { "$HERE/linuxvm.sh" "$@"; }
status=0
for vm in "$@"; do
    dir=${LINUXVM:-$HOME/.local/share/linuxvm}/vms/$vm
    [ -f "$dir/golden.qcow2" ] || { echo "$vm: no golden disk"; status=1; continue; }
    lv stop "$vm" >/dev/null 2>&1
    lv fresh "$vm" >/dev/null || { status=1; continue; }
    lv start "$vm" >/dev/null 2>&1
    up=0
    for _ in $(seq 60); do lv ssh "$vm" true </dev/null >/dev/null 2>&1 && { up=1; break; }; sleep 5; done
    if [ $up = 0 ]; then echo "$vm: no ssh"; lv kill "$vm" >/dev/null 2>&1; lv fresh "$vm" >/dev/null; status=1; continue; fi
    lv scp "$vm" "$extdir/extension.js" new-extension.js >/dev/null 2>&1
    lv scp "$vm" "$extdir/metadata.json" new-metadata.json >/dev/null 2>&1
    lv scp "$vm" "$HERE/sessenv.sh" new-sessenv.sh >/dev/null 2>&1
    [ -f "$extdir/$helper" ] && lv scp "$vm" "$extdir/$helper" new-helper >/dev/null 2>&1
    if ! lv ssh "$vm" "bash -s $uuid $helper" <<'GUEST'
set -e
d=~/.local/share/gnome-shell/extensions/$1
mkdir -p "$d"
cp ~/new-extension.js "$d/extension.js"
cp ~/new-metadata.json "$d/metadata.json"
if [ -f ~/new-helper ]; then
    install -m 755 ~/new-helper "$d/$2"
    rm ~/new-helper
fi
shell=$(gnome-shell --version | sed -n 's/^GNOME Shell \([0-9]*\).*/\1/p')
[ -n "$shell" ] || { echo "no GNOME Shell version"; exit 1; }
if [ "$shell" -ge 46 ] && [ "$shell" -le 48 ]; then
    [ -x "$d/$2" ] || { echo "GNOME Shell $shell needs $2 in the extension folder"; exit 1; }
    if ldd "$d/$2" 2>&1 | grep -q 'not found'; then echo "$2 does not run on this system"; exit 1; fi
fi
up=0
for _ in $(seq 30); do bash ~/new-sessenv.sh >/dev/null 2>&1 && { up=1; break; }; sleep 4; done
[ $up = 1 ] || { echo "no desktop session"; exit 1; }
. ~/sessenv
enabled=$(gsettings get org.gnome.shell enabled-extensions)
case $enabled in
    *"'$1'"*) new= ;;
    '@as []' | '[]') new="['$1']" ;;
    '['*']') new="${enabled%]}, '$1']" ;;
    *) echo "unexpected enabled-extensions: $enabled"; exit 1 ;;
esac
if [ -n "$new" ]; then
    gsettings set org.gnome.shell enabled-extensions "$new"
    gsettings get org.gnome.shell enabled-extensions | grep -qF "'$1'"
    echo enabled
fi
rm ~/new-extension.js ~/new-metadata.json ~/new-sessenv.sh
sync
echo copied
GUEST
    then
        echo "$vm: extension not installed, golden disk left as it was"
        lv kill "$vm" >/dev/null 2>&1; lv fresh "$vm" >/dev/null; status=1; continue
    fi
    lv ssh "$vm" 'sudo systemctl poweroff' </dev/null >/dev/null 2>&1
    for _ in $(seq 30); do pgrep -f "qemu-system.*-name $vm " >/dev/null || break; sleep 2; done
    lv stop "$vm" >/dev/null 2>&1; sleep 3
    if qemu-img commit -q "$dir/disk.qcow2" 2>&1; then cp "$dir/vars.fd" "$dir/golden-vars.fd"; echo "$vm: golden updated"; else echo "$vm: commit failed"; status=1; fi
    lv fresh "$vm" >/dev/null
done
exit $status

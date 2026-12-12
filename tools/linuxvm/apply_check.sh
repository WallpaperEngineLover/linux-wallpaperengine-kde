#!/bin/bash
# apply_check.sh <vm> <app dir | .deb> - the editor's Apply Wallpaper against a real we_manager: the editor starts
# `we-manager --apply <folder>`. A wallpaper folder outside the Workshop is applied once to a running app (second
# instance) and once by a cold start with --apply; each time the engine has to show that folder and the library has
# to list it under "Wallpaper Editor". Prints one PASS|FAIL line per check.
HERE=$(cd "$(dirname "$0")" && pwd)
vm=${1:?usage: $0 <vm> <app dir | .deb>}
app=${2:?usage: $0 <vm> <app dir | .deb>}
ITEMS=(1111948150 1120596121)
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
. "$HERE/wem_lib.sh"

# a switch hot-swaps the running engine through its control file, its command line keeps the first folder
shows() {
    for _ in $(seq 30); do
        sshv "grep -qx 'path=$1' /run/user/\$(id -u)/lwe-control-all 2>/dev/null || pgrep -af '[l]inux-wallpaperengine.bin' | grep -q -- ' $1\$'" && return 0
        sleep 2
    done
    return 1
}

listed() {
    cdp "window.electronAPI.library.getAll().then(l => JSON.stringify(l.filter(w => w.localPath === '$1').map(w => w.id)))" | grep -q '[0-9a-z]'
}

sshv 'pkill -x we-manager; pkill -f "[l]inux-wallpaperengine"; sleep 2; true'
wem_install || { echo "FAIL install"; exit 1; }
wem_steam_lib "${ITEMS[@]}"
wem_engine_fallback

# two copies as the editor leaves them: own folders with project.json, outside the Workshop; the first keeps the
# workshopid of the Workshop item it was made from, as the editor's copy of a published wallpaper does
base=/home/lab/Documents/lwe-editor-apply
sshv "rm -rf $base; mkdir -p $base; cp -a ~/lwe/wp-${ITEMS[0]} $base/first; cp -a ~/lwe/wp-${ITEMS[1]} $base/second; grep -q workshopid $base/first/project.json"

wem_run || { echo "FAIL start"; exit 1; }
cdp "window.electronAPI.library.scan()" >/dev/null
sleep 5

sshv ". ~/sessenv; $wem_start_line --apply $base/first >/dev/null 2>&1 &"
if shows "$base/first"; then pass "a running app applies the folder"; else fail "a running app: the engine does not show $base/first"; fi
if listed "$base/first"; then pass "the folder is in the library"; else fail "the folder is not in the library"; fi
[ "$(sshv 'pgrep -xc we-manager')" -ge 1 ] && pass "the second instance handed over and the app keeps running" || fail "no app left running"

sshv 'pkill -x we-manager; pkill -f "[l]inux-wallpaperengine"; true'
wem_wait_gone
wem_start_line="$wem_start_line --apply $base/second"
wem_run || { echo "FAIL cold start with --apply"; exit 1; }
if shows "$base/second"; then pass "a cold start with --apply applies the folder"; else fail "a cold start: the engine does not show $base/second"; fi
if listed "$base/second"; then pass "the second folder is in the library"; else fail "the second folder is not in the library"; fi

# applied again, as after another edit in the editor: the folder is in the library already
sshv ". ~/sessenv; ${wem_start_line% --apply*} --apply $base/first >/dev/null 2>&1 &"
if shows "$base/first"; then pass "a folder already in the library is applied again"; else fail "applying a known folder again: the engine does not show $base/first"; fi

sshv 'pkill -x we-manager; pkill -f "[l]inux-wallpaperengine"; true'
exit $status

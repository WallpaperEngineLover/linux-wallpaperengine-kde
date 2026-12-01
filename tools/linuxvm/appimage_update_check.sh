#!/bin/bash
# appimage_update_check.sh <vm> <installed WE-Manager.AppImage> <AppImage to serve as v0.99.0> - we_manager's own update
# of an AppImage in a VM's desktop session, against fake_github.py on this host: the app runs from the installed AppImage,
# finds the v0.99.0 release, downloads it next to the old file, checks size and sha256 digest and renames it over the old
# one, then "Restart now" starts the new file. Meant for the repacked AppImage (we_manager's packaging/appimage/postprocess.sh,
# its runtime is not electron-builder's), the two files have to differ. Needs the VM running and its session logged in.
# Prints one PASS|FAIL line per check, leaves nothing running.
HERE=$(cd "$(dirname "$0")" && pwd)
vm=$1 installed=$2 served=$3
{ [ -n "$vm" ] && [ -f "$installed" ] && [ -f "$served" ]; } || { echo "usage: $0 <vm> <installed AppImage> <AppImage to serve>" >&2; exit 2; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }
cdp() { sshv ". ~/sessenv; cd ~/wem; NODE_EXTRA_CA_CERTS= timeout ${CDP_TIMEOUT:-90} python3 cdp.py \"$1\" 2>&1 | cut -c1-${2:-700}"; }

name=$(basename "$installed")
want_old=$(sha256sum "$installed" | cut -d' ' -f1)
want_new=$(sha256sum "$served" | cut -d' ' -f1)
[ "$want_old" != "$want_new" ] || { echo "the installed and the served AppImage are the same file" >&2; exit 2; }

work=$(mktemp -d)
cp "$served" "$work/WE-Manager-0.99.0.AppImage"
mkdir -p "$work/certs"
. "$HERE/fake_github_lib.sh"
fgh_start "$vm" "$work" --release "WallpaperEngineLover/we_manager=v0.99.0:$work/WE-Manager-0.99.0.AppImage"
trap 'kill $fake 2>/dev/null; rm -rf "$work"' EXIT
sleep 3
kill -0 $fake 2>/dev/null || { cat "$work/fake.log"; echo "fake_github did not start (port 443?)"; exit 2; }

sshv 'mkdir -p ~/wem ~/wem-test ~/lwe; pkill -x we-manager 2>/dev/null; for _ in $(seq 20); do pgrep -x we-manager >/dev/null || break; sleep 1; done; rm -f ~/wem-test/*.AppImage*; true'
"$HERE/linuxvm.sh" scp "$vm" "$installed" "wem-test/$name" || exit 1
"$HERE/linuxvm.sh" scp "$vm" "$work/certs/ca.pem" wem/fake-ca.pem
"$HERE/linuxvm.sh" scp "$vm" "$HERE/cdp.py" wem/cdp.py
"$HERE/linuxvm.sh" scp "$vm" "$HERE/sessenv.sh" lwe/sessenv.sh
sshv "chmod +x ~/wem-test/$name; grep -q api.github.com /etc/hosts || echo '10.0.2.2 api.github.com' | sudo tee -a /etc/hosts >/dev/null; bash ~/lwe/sessenv.sh >/dev/null"

sshv ". ~/sessenv; export NODE_EXTRA_CA_CERTS=\$HOME/wem/fake-ca.pem; rm -f ~/wem/app-appimage.log; (setsid nohup ~/wem-test/$name --remote-debugging-port=9222 > ~/wem/app-appimage.log 2>&1 </dev/null &); for _ in \$(seq 40); do grep -q 'DevTools listening' ~/wem/app-appimage.log 2>/dev/null && break; sleep 1; done; sleep 8"
old_main=$(sshv 'pgrep -o -x we-manager')
old_mount=$(sshv "dirname \$(readlink /proc/$old_main/exe)")
[ -n "$old_main" ] && pass "we_manager starts from the installed AppImage (pid $old_main)" || { fail "we_manager did not start: $(sshv 'tail -3 ~/wem/app-appimage.log')"; exit 1; }

cdp 'window.electronAPI.updates.setChecks({app: true, engine: false})' 300 >/dev/null
out=$(cdp 'window.electronAPI.updates.check()' 2500)
kind=$(echo "$out" | grep -o '"appInstall": "[^"]*"' | cut -d'"' -f4)
[ "$kind" = appimage ] && pass "the install kind is appimage" || fail "install kind '$kind': $out"
echo "$out" | grep -q '0.99.0' && pass "app update 0.99.0 offered" || fail "app update not offered: $out"

cdp 'window.electronAPI.updates.installApp()' 1500 >/dev/null
for _ in $(seq 60); do
    got=$(sshv "sha256sum ~/wem-test/$name 2>/dev/null | cut -d' ' -f1")
    [ "$got" = "$want_new" ] && break
    sleep 2
done
[ "$got" = "$want_new" ] && pass "the installed file is now the v0.99.0 AppImage (sha256 matches)" || fail "after installApp the file has sha256 ${got:-none}, wanted $want_new"
left=$(sshv "ls ~/wem-test | grep -c '\.download'; true")
[ "$left" = 0 ] && pass "no .download file is left next to it" || fail "$left .download files left"
mode=$(sshv "stat -c %a ~/wem-test/$name")
[ "$mode" = 755 ] && pass "the new file is executable ($mode)" || fail "mode of the new file is $mode"
sshv ". ~/sessenv; cd ~/wem; timeout 30 python3 cdp.py 'window.electronAPI.updates.restart()' >/dev/null 2>&1; true"

# main processes of the app (no --type= on the command line) with their age, the restarted one is younger than the call
mains() { sshv 'for p in $(pgrep -x we-manager); do tr "\0" " " < /proc/$p/cmdline | grep -q -- "--type=" || echo "$p $(ps -o etimes= -p $p | tr -d " ")"; done'; }
new_main=
for _ in $(seq 40); do
    new_main=$(mains | awk -v old="$old_main" '$1 != old { print $1; exit }')
    [ -n "$new_main" ] && break
    sleep 3
done
sleep 10
echo "     main processes after the restart (pid, age in s): $(mains | tr '\n' ';')"
if [ -n "$new_main" ]; then
    pass "the app restarted (pid $old_main -> $new_main)"
    # Chromium rewrites its environment block, /proc/<pid>/environ is empty for the main process: ask the app, and look at its mount
    kind=$(cdp 'window.electronAPI.updates.check()' 2500 | grep -o '"appInstall": "[^"]*"' | cut -d'"' -f4)
    [ "$kind" = appimage ] && pass "the restarted app still knows it is an AppImage" || fail "the restarted app sees install kind '$kind'"
    mount_dir=$(sshv "dirname \$(readlink /proc/$new_main/exe)")
    # the old process held the file it was started from, the rename left that inode deleted: nothing may still hold it
    live=$(sshv "ls -l /proc/[0-9]*/fd 2>/dev/null | grep -F 'wem-test/$name' | grep -vc deleted; true")
    dead=$(sshv "ls -l /proc/[0-9]*/fd 2>/dev/null | grep -F 'wem-test/$name' | grep -c deleted; true")
    echo "     its mount: $mount_dir (the first one was $old_mount), file handles on the AppImage: $live current, $dead deleted"
    [ "$mount_dir" != "$old_mount" ] && [ "${live:-0}" -gt 0 ] && [ "${dead:-1}" = 0 ] \
        && pass "the new process runs from the replaced AppImage, the old mount is gone" \
        || fail "the restarted app does not run from the replaced file"
    [ "$(sshv 'pgrep -c -x we-manager')" -gt 3 ] && pass "its helper processes are up" || fail "the restarted app has too few processes"
else
    fail "the app did not restart: $(sshv 'tail -5 ~/wem/app-appimage.log | cut -c1-200')"
fi
grep -c "GET" "$work/fake.log" | xargs -I{} echo "     {} requests reached the fake api.github.com"

sshv 'pkill -x we-manager 2>/dev/null; sleep 3; pkill -9 -x we-manager 2>/dev/null; sudo sed -i "/api.github.com/d" /etc/hosts; rm -f ~/wem-test/*.AppImage*; true'
left=$(sshv 'pgrep -c -x we-manager; true')
[ "$left" = 0 ] && pass "nothing left running" || fail "$left we-manager processes left"
exit $status

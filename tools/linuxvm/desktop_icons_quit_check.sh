#!/bin/bash
# desktop_icons_quit_check.sh <vm> <we_manager dist/linux-unpacked | .deb> [screen] - the desktop icons after we_manager is gone, on a
# Plasma Wayland VM (needs gtk4-layer-shell, ~/lwe from prep_guest.sh): with "Keep the icons after quitting" the overlay stays with
# the engine after a normal quit and after a crash, still draws the icons (screenshots with the engine frozen, with and without the
# overlay), is replaced and not doubled by the next start of the app, and ends with the last engine. No process of the app is left after either. With the setting off it goes
# with the app while the engine stays. WEM_LAUNCH and WEM_FLAGS are added to the app's start line.
HERE=$(cd "$(dirname "$0")" && pwd)
vm=$1 app=$2 screen=${3:-Virtual-1}
[ -n "$vm" ] && [ -e "$app" ] || { sed -n '2,6p' "$0"; exit 2; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }
skip() { echo "SKIP $1"; }
. "$HERE/wem_lib.sh"
tmp=$(mktemp -d)
overlays() { sshv 'n=0; for p in $(pgrep -x python3); do tr "\0" " " < /proc/$p/cmdline | grep -q desktop-icons-overlay.py && n=$((n+1)); done; echo $n' | tr -d '[:space:]'; }
engines() { sshv 'pgrep -xc linux-wallpaper || true' | tr -d '[:space:]'; }

wait_overlays() { # wait_overlays <count> <seconds>
    local end=$((SECONDS + $2))
    while [ $SECONDS -lt $end ]; do
        [ "$(overlays)" = "$1" ] && return 0
        sleep 1
    done
    return 1
}
stays() { # stays <what>: ten seconds with the overlay and the engine
    local i
    for i in 1 2 3 4 5; do
        sleep 2
        if [ "$(overlays)" != 1 ] || [ "$(engines)" -lt 1 ]; then
            fail "$1 (after $((i * 2)) s: overlays $(overlays), engines $(engines))"
            return
        fi
    done
    pass "$1"
}
app_gone() { # app_gone <signal>
    sshv "p=\$(pgrep -o -x we-manager); kill -$1 \$p; for _ in \$(seq 20); do [ -d /proc/\$p ] || break; sleep 1; done; [ ! -d /proc/\$p ]" \
        || fail "we_manager still runs after signal $1"
    # helpers of the app that see it is gone, an engine holding their sockets would keep them
    sshv 'for _ in $(seq 10); do pgrep -x we-manager >/dev/null || exit 0; sleep 1; done; exit 1' && pass "no process of the app is left after signal $1" \
        || fail "$(sshv 'pgrep -xc we-manager') processes of the app are left after signal $1"
    sshv 'pkill -x we-manager; true'
}
start() { # start <keep the icons>: the app, then a wallpaper with its overlay
    wem_run || exit 1
    cdp "window.electronAPI.desktopIcons.setAfterQuit($1)" >/dev/null
    cdp 'window.electronAPI.desktopIcons.setAuto(true)' >/dev/null
    cdp 'window.electronAPI.desktopIcons.setEnabled(true)' >/dev/null
    wem_apply 1111948150 "$screen" > "$tmp/apply.txt"
    if ! wait_overlays 1 40 || [ "$(engines)" -lt 1 ]; then
        fail "no wallpaper with its overlay (engines $(engines), overlays $(overlays)): $(cut -c1-200 "$tmp/apply.txt")"
        cleanup
        exit 1
    fi
}
cleanup() { sshv 'pkill -CONT -x linux-wallpaper; pkill -x we-manager; pkill -x python3; pkill -x linux-wallpaper; rm -f "$(xdg-user-dir DESKTOP)"/{notes.txt,data.csv}; true'; }

for _ in $(seq 60); do sshv 'bash ~/lwe/sessenv.sh' >/dev/null 2>&1 && break; sleep 5; done
sshv 'bash ~/lwe/sessenv.sh' >/dev/null 2>&1 || { fail "no desktop session"; exit 1; }
session=$(sshv '. ~/sessenv; echo "$XDG_CURRENT_DESKTOP $XDG_SESSION_TYPE"')
if [[ $session != *KDE*wayland* ]]; then skip "the overlay only exists on Plasma Wayland ($session)"; exit 0; fi
layer_shell() { sshv 'bash -c "ls /usr/lib64/libgtk4-layer-shell.so* /usr/lib/libgtk4-layer-shell.so* /usr/lib/x86_64-linux-gnu/libgtk4-layer-shell.so* 2>/dev/null | head -1"'; }
if [ -z "$(layer_shell)" ]; then
    wem_layer_shell_install >/dev/null 2>&1
    if [ -z "$(layer_shell)" ]; then skip "gtk4-layer-shell can't be installed in the guest, the overlay can't run"; exit 0; fi
fi

cleanup
wem_wait_gone
sshv 'rm -rf ~/.config/we-manager; d=$(xdg-user-dir DESKTOP); mkdir -p "$d"; touch "$d/notes.txt" "$d/data.csv"'
wem_install || exit 1
wem_steam_lib 1111948150
wem_engine_fallback

start true
app_gone TERM
stays "the overlay stays with the engine after quitting the app"
sshv 'pkill -x linux-wallpaper; true'
if wait_overlays 0 15; then pass "the overlay ends with the last engine"; else fail "the overlay outlives the last engine"; fi

start true
app_gone KILL
stays "the overlay stays after the app crashed"
wem_run || exit 1
sleep 8
[ "$(overlays)" = 1 ] && pass "one overlay after the next start of the app" || fail "$(overlays) overlays after the next start of the app"
app_gone TERM
stays "the overlay of the second start stays too"

sshv 'pkill -STOP -x linux-wallpaper'; sleep 2
"$HERE/linuxvm.sh" shot "$vm" "$tmp/with.png" >/dev/null 2>&1
sshv 'pkill -x python3; true'; sleep 2
"$HERE/linuxvm.sh" shot "$vm" "$tmp/without.png" >/dev/null 2>&1
drawn=$(python3 -W ignore - "$tmp" <<'E'
import sys
from PIL import Image, ImageChops
a, b = (Image.open(f'{sys.argv[1]}/{n}.png').convert('L') for n in ('with', 'without'))
# the panel's clock may move on between the two
a, b = (i.crop((0, 0, i.width, i.height * 9 // 10)) for i in (a, b))
print(sum(1 for p in ImageChops.difference(a, b).getdata() if p > 40))
E
)
[ "${drawn:-0}" -ge 300 ] && pass "the icons are drawn without the app ($drawn px)" || fail "no icons drawn without the app (${drawn:-0} px, screenshots in $tmp)"
sshv 'pkill -CONT -x linux-wallpaper; sleep 1; pkill -x linux-wallpaper; true'

start false
app_gone TERM
if wait_overlays 0 15; then pass "setting off: the overlay goes with the app"; else fail "setting off: the overlay stays"; fi
[ "$(engines)" -ge 1 ] && pass "setting off: the engine goes on" || fail "setting off: the engine is gone"

cleanup
[ $status = 0 ] && rm -rf "$tmp"
exit $status

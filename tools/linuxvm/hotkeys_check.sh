#!/bin/bash
# hotkeys_check.sh <vm> <app dir | .deb | .rpm | .flatpak> - we_manager's system-wide playlist keys in a VM's desktop session: a three item
# playlist is started, the system-wide keys are switched on, another window takes the focus, then Ctrl+Alt+PageDown
# (next) is pressed once through QMP and held for HOLD_MS (default 1500, long enough for the session's key auto-repeat):
# the press must move the playlist one item on, the held key one item too, not one per repeat. On a Wayland session
# the desktop's portal may first ask to allow the keys: PORTAL_CONFIRM=1 presses Return for that dialog (only works when it is on top). Prints one
# PASS|FAIL line per check and leaves screenshots in $OUT (default ./hotkeys-<vm>); KEEP=1 leaves the app running.
HERE=$(cd "$(dirname "$0")" && pwd)
vm=${1:?usage: $0 <vm> <app dir | .deb | .rpm | .flatpak>}
app=${2:?usage: $0 <vm> <app dir | .deb | .rpm | .flatpak>}
OUT=${OUT:-hotkeys-$vm}
HOLD_MS=${HOLD_MS:-1500}
ITEMS=(1078208425 1111948150 1120596121)
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
. "$HERE/wem_lib.sh"
mkdir -p "$OUT"

index () { cdp "window.electronAPI.playlist.getState().then(s => JSON.stringify(s.map(x => x.currentIndex)))" | tr -dc '0-9,' | cut -d, -f1; }

send () { "$HERE/linuxvm.sh" keys "$vm" "$@" >/dev/null 2>&1; }
hold () { "$HERE/linuxvm.sh" hold "$vm" "$1" "$2" >/dev/null 2>&1; }

# the session's variables change with every boot (Xwayland takes a new auth file)
"$HERE/linuxvm.sh" scp "$vm" "$HERE/sessenv.sh" lwe/sessenv.sh >/dev/null 2>&1
sshv 'bash ~/lwe/sessenv.sh' >/dev/null 2>&1 || { echo "FAIL no desktop session"; exit 1; }
# an engine left by an earlier run keeps port 9222 (its web host), the app's DevTools port here
sshv 'pkill -x we-manager; pkill -f "[l]inux-wallpaperengine"; sleep 2; true'
wem_install || { echo "FAIL install"; exit 1; }
# the portal registers the app by its menu entry, which only the packages install
if [[ $app == */ || -d $app ]]; then
    sshv "mkdir -p ~/.local/share/applications; printf '[Desktop Entry]\nType=Application\nName=WE Manager\nExec=%s\nIcon=we-manager\n' \"\$HOME/wem/$(basename "$app")/we-manager --no-sandbox\" > ~/.local/share/applications/we-manager.desktop; update-desktop-database ~/.local/share/applications 2>/dev/null; true"
fi
wem_steam_lib "${ITEMS[@]}"
wem_engine_fallback
wem_run || { echo "FAIL start"; exit 1; }
cdp "window.electronAPI.library.scan()" >/dev/null
sleep 5
# a crash an earlier run left (a broken engine) keeps items out of the playlist
cdp "window.electronAPI.diagnostics.resetCrashes()" >/dev/null

ids=$(printf "'%s'," "${ITEMS[@]}")
playlist=$(cdp "window.electronAPI.playlist.create('hotkeys check').then(p => window.electronAPI.playlist.addItems(p.id, [${ids%,}]).then(() => p.id))" | tr -d '"' | tail -1)
[ -n "$playlist" ] && pass "playlist: $playlist" || fail "playlist create"
cdp "window.electronAPI.playlist.start('$playlist')" >/dev/null
sleep 15

# a binding changed by hand in an earlier run stays in the guest's config
cdp "window.electronAPI.hotkeys.set('next', 'Ctrl+Alt+PageDown')" >/dev/null
# GNOME starts in its overview, where the portal's dialog does not get the keyboard
[ -n "${PORTAL_CONFIRM:-}" ] && send esc
state=$(cdp "window.electronAPI.hotkeys.setSystemWide(true).then(s => JSON.stringify({ systemWide: s.systemWide, failed: s.failed, problem: s.problem, portal: s.portal }))")
echo "hotkey state: $state"

if [ -n "${PORTAL_CONFIRM:-}" ]; then
    # GNOME and KDE often open their dialog behind the app's window, where Return does not reach it: raise it from the dash or task bar by hand then
    sleep "${PORTAL_WAIT:-15}"
    "$HERE/linuxvm.sh" shot "$vm" "$OUT/portal_dialog.png" >/dev/null 2>&1
    send ret
    sleep 3
    state=$(cdp "window.electronAPI.hotkeys.get().then(s => JSON.stringify({ failed: s.failed, problem: s.problem, portal: s.portal }))")
    echo "hotkey state after the dialog: $state"
fi

# a key the desktop already uses is refused and shown in the app (XFCE has Ctrl+Alt+End): only "next" is needed here
if echo "$state" | tr -d '\\' | grep -q '"failed":\[[^]]*next'; then
    fail "next not registered: $state"
else
    pass "next registered"
    echo "$state" | tr -d '\\' | grep -q '"failed":\[\]' || echo "note: refused by the desktop: $(echo "$state" | tr -d '\\' | grep -o 'failed":\[[^]]*\]')"
fi

# another program takes the focus, the keys have to work from there
other=$(sshv 'for a in xterm konsole gnome-terminal kgx xfce4-terminal mate-terminal kwrite gnome-text-editor mousepad; do command -v $a >/dev/null && { echo $a; break; }; done')
if [ -n "$other" ]; then
    sshv ". ~/sessenv; nohup $other >/dev/null 2>&1 &"
    sleep 6
    pass "focus taken by $other"
else
    echo "note: no terminal or editor found to take the focus"
fi
"$HERE/linuxvm.sh" shot "$vm" "$OUT/focused.png" >/dev/null 2>&1

first=$(index)
send ctrl-alt-pgdn
sleep 8
second=$(index)
if [ -n "$first" ] && [ -n "$second" ] && [ "$second" = "$(( (first + 1) % ${#ITEMS[@]} ))" ]; then
    pass "a press moves on one item ($first -> $second)"
else
    fail "a press: $first -> $second"
fi

hold ctrl-alt-pgdn "$HOLD_MS"
sleep 10
third=$(index)
if [ -n "$second" ] && [ -n "$third" ] && [ "$third" = "$(( (second + 1) % ${#ITEMS[@]} ))" ]; then
    pass "a key held $HOLD_MS ms moves on one item ($second -> $third)"
else
    fail "a key held $HOLD_MS ms: $second -> $third (more than one step means the auto-repeat got through)"
fi
"$HERE/linuxvm.sh" shot "$vm" "$OUT/after.png" >/dev/null 2>&1

[ -n "${KEEP:-}" ] && exit $status
[ -n "$other" ] && sshv "pkill -f '[${other:0:1}]${other:1}'; true"
cdp "window.electronAPI.hotkeys.setSystemWide(false).then(() => window.electronAPI.playlist.stop()).then(() => window.electronAPI.playlist.getAll()).then(list => Promise.all(list.filter(p => p.title === 'hotkeys check').map(p => window.electronAPI.playlist.delete(p.id))))" >/dev/null
sshv 'pkill -x we-manager; pkill -f "[l]inux-wallpaperengine"; true'
exit $status

#!/bin/bash
# editor_check.sh <vm> [shots dir] - the portable build's lwe-editor (the candidate copied to ~/lwe/lwe-hints by release_check.sh) in a
# VM's desktop session, the way a user of the tarball starts it: every library resolves (the launcher puts the bundled fallback copies
# on the path, the system's Qt is used where the distribution has one), the editor's own smoke run passes on every Qt platform the
# session offers (Wayland, xcb), a library scene opened as a project is drawn through the engine next to it and the window is saved,
# a real window in the session (started through the profile's WEM_LAUNCH where an ssh session's end kills its children) shows up on the VM's screen, keeps running, and closing it leaves no editor or engine process behind.
# The session must be running (sessenv). One PASS|FAIL|SKIP line per check, pictures go to the shots dir (default /tmp).
HERE=$(cd "$(dirname "$0")" && pwd)
vm=$1 shots=${2:-/tmp}
[ -n "$vm" ] || { sed -n '2,8p' "$0"; exit 2; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }
skip() { echo "SKIP $1"; }
mkdir -p "$shots"

editor='$HOME/lwe/lwe-hints/lwe-editor'
assets='$HOME/lwe/assets'
scene='$HOME/lwe/wp-1120596121'

sshv "test -x $editor" && pass "lwe-editor is in the candidate" || { fail "no lwe-editor in ~/lwe/lwe-hints"; exit 1; }

missing=$(sshv "$editor --check-libraries 2>&1 | grep 'not found'")
[ -z "$missing" ] && pass "every library of lwe-editor resolves" || fail "missing libraries: $(echo "$missing" | tr '\n' ' ')"
echo "     Qt6Core from: $(sshv "$editor --check-libraries 2>&1 | grep -m1 'libQt6Core.so.6 =>' | sed 's/^[[:space:]]*//'")"

sshv 'mkdir -p ~/edcheck; rm -f ~/edcheck/*; pkill -f "[l]we-editor" 2>/dev/null; true'

platforms=
[ -n "$(sshv '. ~/sessenv; echo $WAYLAND_DISPLAY')" ] && platforms="wayland"
[ -n "$(sshv '. ~/sessenv; echo $DISPLAY')" ] && platforms="$platforms xcb"
[ -n "$platforms" ] || { skip "the session has no Wayland or X display"; exit $status; }

picture_ok() {  # <file> - a real window: big enough and not one flat colour
    python3 -I - "$1" <<'EOF'
import sys
from PIL import Image
image = Image.open(sys.argv[1]).convert("RGB")
width, height = image.size
colours = len(image.resize((200, 150)).getcolors(30000) or [])
sys.exit(0 if width >= 800 and height >= 500 and colours >= 40 else 1)
EOF
}

for platform in $platforms; do
    out=$(sshv ". ~/sessenv; QT_QPA_PLATFORM=$platform timeout 240 $editor --smoke --assets $assets 2>&1 | tail -6")
    if echo "$out" | grep -q "smoke check: PASS"; then
        pass "$platform: the editor's smoke run passes"
    else
        fail "$platform: smoke run: $(echo "$out" | tail -3 | tr '\n' '|')"
        # which copies of the X keyboard libraries the failed run loads, and what the session hands it
        sshv ". ~/sessenv; rm -f /tmp/edlibs.*; QT_QPA_PLATFORM=$platform LD_DEBUG=libs LD_DEBUG_OUTPUT=/tmp/edlibs timeout 240 $editor --smoke --assets $assets >/dev/null 2>&1; grep -h 'calling init: .*xkb' /tmp/edlibs.* | sort -u; env | grep -E '^(LD_|QT_|XKB|GTK_IM|XMODIFIERS)' | sort" \
            | sed 's/^/     /'
    fi

    sshv ". ~/sessenv; QT_QPA_PLATFORM=$platform timeout 240 $editor --assets $assets --grab \$HOME/edcheck/$platform.png $scene > ~/edcheck/grab-$platform.log 2>&1"
    size=$(sshv "stat -c %s ~/edcheck/$platform.png 2>/dev/null || echo 0")
    if [ "$size" -gt 20000 ]; then
        sshv "cat ~/edcheck/$platform.png" > "$shots/editor-grab-$platform.png"
        picture_ok "$shots/editor-grab-$platform.png" && pass "$platform: a picture of the window with the scene drawn in it ($size bytes)" \
            || fail "$platform: the picture of the window is flat or too small ($size bytes)"
    else
        fail "$platform: no picture of the window ($size bytes): $(sshv 'tail -3 ~/edcheck/grab-'$platform'.log' | tr '\n' '|')"
    fi
done

"$HERE/linuxvm.sh" shot "$vm" "$shots/editor-desktop.png" >/dev/null 2>&1
sshv ". ~/sessenv; (${WEM_LAUNCH:-} setsid nohup $editor --assets $assets $scene > ~/edcheck/live.log 2>&1 </dev/null &); sleep 40"
alive=$(sshv 'pgrep -fc "[l]we-editor.bin"')
if [ "${alive:-0}" -gt 0 ]; then pass "the editor stays open"; else fail "the editor ended: $(sshv 'tail -5 ~/edcheck/live.log' | tr '\n' '|')"; fi
"$HERE/linuxvm.sh" shot "$vm" "$shots/editor-live.png" >/dev/null 2>&1
if [ -s "$shots/editor-live.png" ] && [ -s "$shots/editor-desktop.png" ]; then
    python3 -I - "$shots/editor-desktop.png" "$shots/editor-live.png" <<'EOF' && pass "the editor's window is on the screen" || fail "the screen looks like the bare desktop, no editor window"
import sys
from PIL import Image, ImageChops, ImageStat
a, b = (Image.open(p).convert("L") for p in sys.argv[1:3])
histogram = ImageChops.difference(a, b).resize((192, 108)).histogram()
changed = sum(histogram[9:]) / (192 * 108)
print(f"     {changed:.0%} of the screen differs from the bare desktop")
sys.exit(0 if changed > 0.05 else 1)
EOF
else
    skip "no screenshot of the VM's display"
fi
sshv 'pkill -TERM -f "[l]we-editor.bin"; sleep 8; true'
left=$(sshv 'pgrep -fc "[l]we-editor.bin|[l]inux-wallpaperengine"')
[ "${left:-0}" = 0 ] && pass "closing the editor leaves no editor or engine process behind" || { fail "processes left after closing: $left"; sshv 'pkill -KILL -f "[l]we-editor.bin"; pkill -KILL -f "[l]inux-wallpaperengine"; true'; }
exit $status

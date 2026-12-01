#!/bin/bash
# editor_flatpak_check.sh <vm> <app id> [bundle.flatpak] - lwe-editor inside an installed Flatpak (we_manager's bundle or the Flathub
# build) in a VM's desktop session: the libraries all resolve inside the sandbox, the editor's own smoke run draws a window
# (Wayland and, when the session has XWayland, xcb), saves a picture of it and the engine preview comes from the engine next
# to it. The session must be running (sessenv). One PASS|FAIL line per check.
HERE=$(cd "$(dirname "$0")" && pwd)
vm=$1 app=$2 bundle=$3
[ -n "$vm" ] && [ -n "$app" ] || { sed -n '2,5p' "$0"; exit 2; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }

if [ -n "$bundle" ]; then
    sshv 'mkdir -p ~/wem'
    "$HERE/linuxvm.sh" scp "$vm" "$bundle" wem/app.flatpak
    sshv "flatpak --user remote-add --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo; flatpak --user install -y --noninteractive --reinstall ~/wem/app.flatpak >/tmp/fp-install.log 2>&1" && pass "the bundle installs" || { fail "the bundle does not install: $(sshv 'tail -3 /tmp/fp-install.log')"; exit 1; }
fi

run="flatpak run --command=lwe-editor $app"
editor=$(sshv "flatpak run --command=sh $app -c 'readlink -f /app/bin/lwe-editor'" 2>&1)
[ -n "$editor" ] && sshv "flatpak run --command=test $app -x \"$editor\"" && pass "lwe-editor is in the Flatpak: $editor" || { fail "no lwe-editor in the Flatpak: $editor"; exit 1; }

# the portable launcher puts the bundled fallback libraries on the path (--check-libraries prints its ldd -r), a build from source has the program itself
missing=$(sshv "flatpak run --command=sh $app -c 'if head -c2 \"$editor\" | grep -q \"#!\"; then \"$editor\" --check-libraries; else ldd \"$editor\"; fi 2>&1 | grep \"not found\"'" 2>&1)
[ -z "$missing" ] && pass "every library of lwe-editor resolves in the sandbox" || fail "missing libraries: $missing"
plugins=$(sshv "flatpak run --command=sh $app -c 'ls /app/lib/qt6/plugins/platforms /app/lib/linux-wallpaperengine-kde/plugins/platforms 2>/dev/null | tr \"\\n\" \" \"'")
echo "     Qt platform plugins: $plugins"

sshv 'mkdir -p ~/edcheck; rm -f ~/edcheck/*'
for platform in wayland xcb; do
    extra=; [ $platform = xcb ] && extra=--socket=x11
    case $platform in
    wayland) [ -n "$(sshv '. ~/sessenv; echo $WAYLAND_DISPLAY')" ] || { echo "SKIP $platform: the session has no Wayland display"; continue; } ;;
    xcb) [ -n "$(sshv '. ~/sessenv; echo $DISPLAY')" ] || { echo "SKIP $platform: the session has no X display"; continue; } ;;
    esac
    out=$(sshv ". ~/sessenv; QT_QPA_PLATFORM=$platform timeout 240 flatpak run --env=QT_QPA_PLATFORM=$platform $extra --command=lwe-editor $app --smoke --assets \$HOME/lwe/assets 2>&1 | tail -8")
    echo "$out" | grep -q "smoke check: PASS" && pass "$platform: the editor's smoke run passes" || fail "$platform: smoke run: $(echo "$out" | tail -4 | tr '\n' '|')"
    sshv ". ~/sessenv; QT_QPA_PLATFORM=$platform timeout 240 flatpak run --env=QT_QPA_PLATFORM=$platform $extra --command=lwe-editor $app --assets \$HOME/lwe/assets --grab \$HOME/edcheck/$platform.png \$HOME/lwe/wp-1120596121 2>&1 | tail -4" | sed 's/^/     /'
    size=$(sshv "stat -c %s ~/edcheck/$platform.png 2>/dev/null || echo 0")
    [ "$size" -gt 20000 ] && pass "$platform: a picture of the window ($size bytes)" || fail "$platform: no picture of the window ($size bytes)"
    "$HERE/linuxvm.sh" ssh "$vm" "cat ~/edcheck/$platform.png" > "${EDITOR_SHOTS:-/tmp}/editor-$app-$platform.png" 2>/dev/null </dev/null
done

sshv ". ~/sessenv; (setsid nohup $run --assets \$HOME/lwe/assets > ~/edcheck/live.log 2>&1 </dev/null &); sleep 25"
alive=$(sshv 'pgrep -fc "[l]we-editor"')
[ "$alive" -gt 0 ] && pass "the editor stays open ($alive processes)" || fail "the editor ended: $(sshv 'tail -5 ~/edcheck/live.log')"
sshv 'pkill -f "[l]we-editor" 2>/dev/null; sleep 2; true'
exit $status

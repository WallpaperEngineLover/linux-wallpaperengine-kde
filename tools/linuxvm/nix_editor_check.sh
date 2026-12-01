#!/bin/bash
# nix_editor_check.sh <vm> <engine source tarball (a lwe/ tree)> - nix/package.nix in a VM: installs Nix (Determinate installer, daemon,
# sandbox on), builds the flake's default package from the tarball (V8 is Node.js built with --shared, so the first build
# is long), checks lwe-editor's libraries and Qt wrapper, and runs the editor's smoke run in the VM's desktop session.
# LINUXVM_CPUS / LINUXVM_MEM size the VM when it is started here. One PASS|FAIL line per check, the VM stays up (stop it yourself).
HERE=$(cd "$(dirname "$0")" && pwd)
vm=$1 tarball=$2
[ -n "$vm" ] && [ -f "$tarball" ] || { sed -n '2,5p' "$0"; exit 2; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }

sshv 'export PATH=/nix/var/nix/profiles/default/bin:$PATH; command -v nix >/dev/null 2>&1 || { curl -sSfL https://install.determinate.systems/nix | sudo sh -s -- install --no-confirm >/tmp/nix-install.log 2>&1; }; sudo systemctl start determinate-nixd.socket nix-daemon.socket; . /nix/var/nix/profiles/default/etc/profile.d/nix-daemon.sh; nix --version' && pass "nix is installed, the daemon runs" || { fail "nix did not install: $(sshv 'tail -5 /tmp/nix-install.log')"; exit 1; }
"$HERE/linuxvm.sh" scp "$vm" "$tarball" engine-src.tar.gz
sshv 'rm -rf ~/lwe-src && mkdir ~/lwe-src && tar -xzf ~/engine-src.tar.gz -C ~/lwe-src'
echo "nix build started $(date +%H:%M)"
sshv '. /nix/var/nix/profiles/default/etc/profile.d/nix-daemon.sh; cd ~/lwe-src/lwe && nix build --extra-experimental-features "nix-command flakes" "path:$PWD#default" --print-build-logs -o ~/lwe-result >/tmp/nix-build.log 2>&1' && pass "nix build finishes" || { fail "nix build failed: $(sshv 'tail -25 /tmp/nix-build.log')"; exit 1; }
editor=$(sshv 'readlink -f ~/lwe-result/bin/lwe-editor')
[ -n "$editor" ] && pass "lwe-editor is in the package: $editor" || { fail "no lwe-editor in the package"; exit 1; }
sshv 'grep -a -c "QT_PLUGIN_PATH" ~/lwe-result/opt/linux-wallpaperengine-kde/lwe-editor' | grep -q '^[1-9]' && pass "the editor is wrapped with Qt's plugin path" || fail "the editor is not wrapped"
sshv 'grep -a -q "dbus-1.16.*/bin" ~/lwe-result/opt/linux-wallpaperengine-kde/lwe-editor' && pass "the wrapper has dbus-daemon on its PATH" || fail "no dbus-daemon on the wrapper's PATH"
# a Nix program finds the GPU drivers at /run/opengl-driver (NixOS makes it); this VM is Fedora, so Nix's own Mesa stands in for it
sshv '. /nix/var/nix/profiles/default/etc/profile.d/nix-daemon.sh; [ -e /run/opengl-driver ] || sudo ln -sfn "$(nix build --extra-experimental-features "nix-command flakes" --no-link --print-out-paths nixpkgs#mesa | head -1)" /run/opengl-driver; ls /run/opengl-driver/lib/dri 2>/dev/null | head -3'
for platform in wayland xcb; do
    out=$(sshv ". ~/sessenv; QT_QPA_PLATFORM=$platform timeout 240 ~/lwe-result/bin/lwe-editor --smoke --assets \$HOME/lwe/assets --grab \$HOME/nix-$platform.png 2>&1 | tail -6")
    echo "$out" | grep -q "smoke check: PASS" && pass "$platform: the editor's smoke run passes" || fail "$platform: smoke run: $(echo "$out" | tail -4 | tr '\n' '|')"
done
sshv ". ~/sessenv; QT_QPA_PLATFORM=wayland timeout 240 ~/lwe-result/bin/lwe-editor --assets \$HOME/lwe/assets --grab \$HOME/nix-grab.png \$HOME/lwe/wp-1120596121 2>&1 | tail -4" | sed 's/^/     /'
size=$(sshv 'stat -c %s ~/nix-grab.png 2>/dev/null || echo 0')
[ "$size" -gt 20000 ] && pass "a picture of the window with a scene drawn through the engine ($size bytes)" || fail "no picture of the window ($size bytes)"
"$HERE/linuxvm.sh" ssh "$vm" 'cat ~/nix-grab.png' > "${EDITOR_SHOTS:-/tmp}/editor-nix.png" 2>/dev/null </dev/null
exit $status

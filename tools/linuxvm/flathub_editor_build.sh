#!/bin/bash
# flathub_editor_build.sh <vm> <engine source tarball (a lwe/ tree)> - builds we_manager's Flathub manifest (the engine from source with Qt 6
# and dbus-daemon modules, $WEM_DIR/packaging/flathub) in a VM up to the engine module and installs it, then runs editor_flatpak_check.sh
# on the installed app. The Electron app module is left out (not part of the editor), and so is the BaseApp. flatpak-builder needs user
# namespaces, which the dev sandbox has none of. LINUXVM_CPUS / LINUXVM_MEM size the VM (started fresh here, left running).
HERE=$(cd "$(dirname "$0")" && pwd)
vm=$1 tarball=$2
WEM_DIR=${WEM_DIR:-/workspace/we_manager}
app=io.github.WallpaperEngineLover.we_manager
[ -n "$vm" ] && [ -f "$tarball" ] || { sed -n '2,6p' "$0"; exit 2; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 - "$WEM_DIR/packaging/flathub/$app.yml" "$work/$app.yml" <<'PY'
import sys, yaml
source, target = sys.argv[1:]
manifest = yaml.safe_load(open(source))
for key in ('base', 'base-version', 'sdk-extensions'):
    manifest.pop(key, None)
manifest['command'] = 'lwe-editor'
modules = []
for module in manifest['modules']:
    if module['name'] == 'we-manager':
        break
    if module['name'] == 'linux-wallpaperengine':
        module['sources'] = [s for s in module['sources'] if s.get('type') != 'git']
        module['sources'].insert(0, {'type': 'archive', 'path': 'engine-src.tar.gz'})
    modules.append(module)
manifest['modules'] = modules
yaml.safe_dump(manifest, open(target, 'w'), sort_keys=False, width=200)
PY
cp "$tarball" "$work/engine-src.tar.gz"
sshv 'sudo dnf install -y flatpak-builder >/tmp/dnf.log 2>&1 || tail -3 /tmp/dnf.log; rm -rf ~/fhbuild; mkdir -p ~/fhbuild'
for f in "$work"/*; do "$HERE/linuxvm.sh" scp "$vm" "$f" "fhbuild/$(basename "$f")"; done
echo "flatpak-builder started $(date +%H:%M)"
sshv "flatpak --user remote-add --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
cd ~/fhbuild && flatpak-builder --user --disable-rofiles-fuse --install-deps-from=flathub --force-clean --install build-dir $app.yml >/tmp/fhb.log 2>&1" || { echo "FAIL flatpak-builder: $(sshv 'tail -30 /tmp/fhb.log')"; exit 1; }
echo "PASS the Flathub manifest builds up to the engine ($(date +%H:%M))"
exec "$HERE/editor_flatpak_check.sh" "$vm" "$app"

#!/bin/bash
# scene_shot.sh <scene dir> <out.png> [wait seconds]  - live WE 2.8.42 on real Windows (the VM must be running, winvm.sh start)
# copies the scene folder into the share and on to C:\winvm\tests, starts WE on it in a window, hides the "Wallpaper UI"
# pop-up and writes the window's client area as a PNG. The window is whatever fits the VM's screen (about 1284x781 at 1280x800),
# so scenes are shown at that size: probes that read pixels by fractions of the scene work, absolute pixels don't.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
WINVM=${WINVM:-$HOME/.local/share/winvm}
SCENE=$(cd "$1" && pwd); OUT=$2; WAIT=${3:-30}
NAME=$(basename "$SCENE")
case $NAME in cmd | out | out2 | in) echo "a scene folder called $NAME would replace the agent's own, rename it" >&2; exit 1 ;; esac
[ "$SCENE" -ef "$WINVM/share/$NAME" ] || { rm -rf "$WINVM/share/$NAME"; cp -r "$SCENE" "$WINVM/share/$NAME"; }
# one agent job per step: the agent runs jobs one after the other and a stuck one blocks all that follow (winvm.sh run waits up to
# 10 minutes for it), so every step gets a timeout; if one fires, `winvm.sh kill && winvm.sh start` and wait for the agent
vm() { timeout 90 "$HERE/winvm.sh" run -c "$1" >/dev/null || { echo "VM step failed or timed out: $1" >&2; exit 1; }; }
vm "Stop-Process -Name wallpaper64,wallpaper32,wallpaperui64,webwallpaper64 -Force -ErrorAction SilentlyContinue"
vm "Remove-Item -Recurse -Force C:\\winvm\\tests\\$NAME -ErrorAction SilentlyContinue"
vm "robocopy \\\\10.0.2.4\\qemu\\$NAME C:\\winvm\\tests\\$NAME /E /NFL /NDL /NJH /NJS | Out-Null"
"$HERE/winvm.sh" launch 'C:\winvm\we28\wallpaper64.exe' "-control openWallpaper -file C:\\winvm\\tests\\$NAME\\scene.json -monitor 0 -playInWindow -silent" >/dev/null
sleep "$WAIT"
RECT=$("$HERE/winvm.sh" run "$HERE/we_window.ps1" | grep '^client' | tail -1)
"$HERE/winvm.sh" shot "$OUT.full.png" >/dev/null
read -r _ X Y W H <<<"$RECT"
python3 -c "
from PIL import Image
im = Image.open('$OUT.full.png'); im.crop(($X, $Y, $X+$W, $Y+$H)).save('$OUT')"
echo "client $X $Y $W $H -> $OUT"

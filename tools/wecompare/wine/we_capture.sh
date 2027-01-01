#!/bin/bash
# usage: we_capture.sh <scene dir or scene.json/scene.pkg> [seconds before capture]
# RenderDoc capture of one frame of real WE 2.8.42 (DXVK -> Vulkan on the GPU, isolated display :98).
# Prints the .rdc path; inspect it with tools/rdc_dump.py using DISPLAY=:98 (Xvfb has no DRI3, replay output asserts there)
ulimit -c 0
S=${WE_LIVE_DIR:-$HOME/.local/share/we_live}
bash "$(dirname "$0")/we_display.sh" >/dev/null || exit 1
pgrep -f "Xvfb :97" >/dev/null || { Xvfb :97 -screen 0 1920x1080x24 -nolisten tcp >/dev/null 2>&1 & sleep 1; }
# WE_HOLD="x,y" warps the pointer there (screen px on :98) and holds the left button down while the frame is captured
# WE_WINE_DIR=<other Wine build root> with its own WE_PREFIX (README); default is system Wine and $S/wineprefix
# WE_PROTON=<name> picks an installed Proton build (proton.sh) instead
[ -n "$WE_PROTON" ] && { eval "$(bash "$(dirname "$0")/proton.sh" env "$WE_PROTON")" || exit 1; }
WINE=${WE_WINE_DIR:+$WE_WINE_DIR/bin/wine}; [ -x /usr/lib/wine/wine64 ] && SYS_WINE=/usr/lib/wine/wine64 || SYS_WINE=$(command -v wine); WINE=${WINE:-$SYS_WINE}
WINESERVER=${WE_WINE_DIR:+$WE_WINE_DIR/bin/wineserver}; [ -x /usr/lib/wine/wineserver ] && SYS_WINESERVER=/usr/lib/wine/wineserver || SYS_WINESERVER=$(command -v wineserver); WINESERVER=${WINESERVER:-$SYS_WINESERVER}
export WINEPREFIX=${WE_PREFIX:-$S/wineprefix} DISPLAY=:98 WINEDEBUG=${WE_WINEDEBUG:--all} DXVK_LOG_PATH=$S
# Wine must only see the isolated :98, not the desktop session (wayland-0, D-Bus) in the shared runtime dir
unset WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS; export XDG_RUNTIME_DIR=$S/run
# keep Wine off the desktop's audio server (a shared /run/user/<uid>/pulse would play the wallpaper's sounds on real speakers and feed real system audio to the visualizers)
export PULSE_SERVER=unix:$S/run/no-pulse PIPEWIRE_REMOTE=$S/run/no-pipewire ALSA_CONFIG_PATH=/dev/null
export VK_ADD_IMPLICIT_LAYER_PATH=$S/vklayer ENABLE_VULKAN_RENDERDOC_CAPTURE=1
$WINESERVER -k 2>/dev/null; sleep 3
set -- "$(realpath -s "$1")" "${@:2}"
cd $S/we28 || exit 1
F=$1; [ -d "$F" ] && F=$F/scene.json
WIN=$(echo "Z:$F" | tr '/' '\\')
nohup $WINE wallpaper64.exe -control openWallpaper -file "$WIN" -monitor 0 -playInWindow -silent > $S/we_run_last.log 2>&1 &
sleep ${2:-30}
PID=$(pgrep -f "wallpaper64.exe -control" | head -1)
python3 - <<'PY'
from Xlib import display
d = display.Display(':98')
def walk(w):
    for c in w.query_tree().children:
        yield c
        yield from walk(c)
for w in walk(d.screen().root):
    try:
        if w.get_wm_name() == 'Wallpaper UI':
            w.unmap()
    except Exception:
        pass
d.sync()
PY
if [ -n "$WE_HOLD" ]; then
python3 - "$WE_HOLD" <<'PY'
import sys, time
from Xlib import display
from Xlib.ext import xtest
d = display.Display(':98')
x, y = map(int, sys.argv[1].split(','))
for k in range(10):
    xtest.fake_input(d, 6, x=x + (10 - k), y=y); d.sync(); time.sleep(0.05)
xtest.fake_input(d, 6, x=x, y=y); d.sync(); time.sleep(0.4)
xtest.fake_input(d, 4, detail=1); d.sync()
PY
fi
# qrenderdoc only has the xcb platform; it runs on the isolated Xvfb :97 (analytics already opted out in ~/.renderdoc)
env -u WAYLAND_DISPLAY -u VK_ADD_IMPLICIT_LAYER_PATH -u ENABLE_VULKAN_RENDERDOC_CAPTURE RD_PID=$PID RD_TRIGGER_OUT=$S/rd_trigger.out \
    QT_QPA_PLATFORM=xcb DISPLAY=:97 timeout 90 qrenderdoc --python $S/rd_trigger.py >/dev/null 2>&1
$WINESERVER -k 2>/dev/null
head -1 $S/rd_trigger.out

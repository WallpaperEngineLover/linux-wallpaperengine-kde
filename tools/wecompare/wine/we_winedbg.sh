#!/bin/bash
# we_winedbg.sh <scene dir> <winedbg commands file> <out file>
# Runs the live rig's WE (WE_INSTALL, default we29) on the isolated :98 under winedbg from the first instruction, so
# breakpoints catch what happens while the wallpaper loads (gdb attaching to a running WE comes too late for that).
# Commands file example: "break *0x14019e560", then "cont" / "x /200x $rsp" pairs, then "quit". `bt` fails under
# this Wine with "Unknown thread id": dump the stack and look for return addresses instead. The addresses are those
# of the exe the rig runs (2.9.50 since 2026-12-16), not of the 2.9.23 database. T= sets the timeout (default 150 s).
SCENE=$1; CMDS=$2; OUT=$3
S=${WE_LIVE_DIR:-$HOME/.local/share/we_live}
WINE_DIR=${WE_WINE_DIR:-$HOME/.local/share/wine11/opt/wine-stable}
bash "$(dirname "$0")/we_display.sh" >/dev/null
export WINEPREFIX=${WE_PREFIX:-$S/wineprefix11} WINEDEBUG=-all DISPLAY=:98 XDG_RUNTIME_DIR=$S/run DXVK_LOG_PATH=$S
export PULSE_SERVER=unix:$S/run/no-pulse PIPEWIRE_REMOTE=$S/run/no-pipewire ALSA_CONFIG_PATH=$S/run/asound-null.conf
unset WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
ulimit -c 0
"$WINE_DIR/bin/wineserver" -k 2>/dev/null; sleep 1
win() { echo "Z:$(realpath -m "$1")" | tr '/' '\\'; }
INSTALL=$S/${WE_INSTALL:-we29}
cd "$INSTALL" || exit 1
timeout "${T:-150}" "$WINE_DIR/bin/wine" winedbg "$(win "$INSTALL/wallpaper64.exe")" -control openWallpaper \
	-file "$(win "$SCENE/project.json")" -monitor 0 -playInWindow -silent < "$CMDS" > "$OUT" 2>&1
"$WINE_DIR/bin/wineserver" -k 2>/dev/null

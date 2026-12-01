#!/bin/bash
# usage: we_ui.sh start | shot <out.png> | click <x> <y> | stop
# real Wallpaper Engine 2.8.42 UI (wallpaper64.exe started without -silent spawns wallpaperui.exe with -weuimain and its IPC) under Wine on the
# isolated GPU display :98, in a private install folder ($S/we_editor: links to the Steam install's ui, locale, assets, plugins and bin, its own
# empty projects folder and config.json). wallpaperui.exe started by hand only shows "UI improperly started".
# Reached 2026-11-20: welcome dialog, main window (Wallpaper Editor button), the editor window (menu bar, Imported Files, Preview);
# the editor window drew but did not react to xdotool clicks, hover or keys. The UI refuses remote debugging arguments on purpose.
S=${WE_LIVE_DIR:-$HOME/.local/share/we_live}
E=$S/we_editor
export WINEPREFIX=${WE_PREFIX:-$S/wineprefix} DISPLAY=:98 WINEDEBUG=-all
unset WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
export XDG_RUNTIME_DIR=$S/run PULSE_SERVER=unix:$S/run/no-pulse PIPEWIRE_REMOTE=$S/run/no-pipewire ALSA_CONFIG_PATH=/dev/null
W=${LWE_WE_DIR:-/workspace/SteamLibrary/steamapps/common/wallpaper_engine}
case $1 in
start)
    bash "$(dirname "$0")/we_display.sh" >/dev/null || exit 1
    if [ ! -d $E ]; then
        mkdir -p $E/projects
        for d in ui locale assets plugins; do ln -s $W/$d $E/$d; done
        ln -s $W/distribution/bin $E/bin
        cp $S/we28/config.json $S/we28/version.json $E/
        ln -s $S/we28/wallpaper64.exe $E/wallpaper64.exe
    fi
    ulimit -c 0
    wineserver -k 2>/dev/null; sleep 4
    cd $E && nohup wine "Z:${E//\//\\}\\wallpaper64.exe" > $S/ui_run.log 2>&1 < /dev/null &
    sleep 40; echo started ;;
shot) import -window root "$2" ;;
click) xdotool mousemove "$2" "$3"; sleep 0.5; xdotool click 1 ;;
stop) wineserver -k ;;
*) sed -n 2,3p "$0" ;;
esac

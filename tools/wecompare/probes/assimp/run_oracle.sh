#!/bin/bash
# run_oracle.sh <model file> [flags hex] [name=int ...]: the original's Assimp on a model (assimp_oracle.exe under Wine), text on stdout.
# Default flags and properties are resourcecompiler64's for .fbx (0x2629A4B; sub_14009C210 sets PP_SBBC_MAX_BONES 128, PP_LBW_MAX_WEIGHTS 4,
# IMPORT_FBX_PRESERVE_PIVOTS 0, AI_CONFIG_IMPORT_REMOVE_EMPTY_BONES 0, PP_SBP_REMOVE 3). Build the exe: python3 -m ziglang cc -target
# x86_64-windows-gnu -o assimp_oracle.exe assimp_oracle.c
ulimit -c 0
HERE=$(cd "$(dirname "$0")" && pwd)
S=${WE_LIVE_DIR:-$HOME/.local/share/we_live}
[ -x /usr/lib/wine/wine64 ] && SYS_WINE=/usr/lib/wine/wine64 || SYS_WINE=$(command -v wine64 || command -v wine)
WINE=${WE_WINE:-$SYS_WINE}
export WINEPREFIX=${WE_PREFIX:-$S/wineprefix} WINEDEBUG=${WE_WINEDEBUG:--all} DISPLAY=
unset WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS; export XDG_RUNTIME_DIR=$S/run
export WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree,mshtml=d"
MODEL=$(realpath "$1")
FLAGS=${2:-2629A4B}
shift $(($# < 2 ? $# : 2))
[ $# -eq 0 ] && set -- PP_SBBC_MAX_BONES=128 PP_LBW_MAX_WEIGHTS=4 IMPORT_FBX_PRESERVE_PIVOTS=0 AI_CONFIG_IMPORT_REMOVE_EMPTY_BONES=0 PP_SBP_REMOVE=3
win() { echo "Z:$(realpath -m "$1")" | tr '/' '\\'; }
cd "$S/${WE_INSTALL:-we29}/bin" || exit 1
timeout "${WE_COMPILE_TIMEOUT:-120}" "$WINE" "$(win "$HERE/assimp_oracle.exe")" assimp-vc143-mt64.dll "$(win "$MODEL")" "$FLAGS" "$@"

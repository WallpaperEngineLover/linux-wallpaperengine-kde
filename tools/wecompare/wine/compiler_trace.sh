#!/bin/bash
# compiler_trace.sh <input below a models/ directory> <block list> [conts]
# Runs the real resourcecompiler64.exe (-mdl) under winedbg with a breakpoint on each address of <block list>
# (tools/reversing/ida_basic_blocks.py) and prints the blocks it reached, in order: the last ones show where a
# silent refusal (exit 2 without a message) happens. winedbg takes about 99 breakpoints, split longer lists.
IN=$1; BB=$2; N=${3:-2000}
S=${WE_LIVE_DIR:-$HOME/.local/share/we_live}
WINE=${WE_WINE:-$HOME/.local/share/wine11/opt/wine-stable/bin/wine}
export WINEPREFIX=${WE_PREFIX:-$S/wineprefix11} WINEDEBUG=-all DISPLAY= WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree,mshtml=d"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/out/models"
cp -r "$(dirname "$(dirname "$(realpath "$IN")")")" "$T/root"
win() { echo "Z:$(realpath -m "$1")" | tr '/' '\\'; }
{ while read -r a; do echo "break *$a"; done < "$BB"; for _ in $(seq "$N"); do echo cont; done; echo quit; } > "$T/commands"
cd "$S/${WE_INSTALL:-we29}/bin" || exit 1
timeout 300 "$WINE" winedbg "$(win "$S/${WE_INSTALL:-we29}/bin/resourcecompiler64.exe")" -mdl -i "$(win "$T/root/models/$(basename "$IN")")" \
	-o "$(win "$T/out/models/out.mdl")" < "$T/commands" 2>&1 |
	grep -o "Stopped on breakpoint [0-9]* at 0x0*[0-9a-f]*" | awk '{print "0x" substr($6, 3)}' | sed 's/^0x0*/0x/'

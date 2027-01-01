#!/bin/bash
# usage: we_compile.sh tex <image> <out.tex> [tex-json file]
#        we_compile.sh mdl <puppet json under a models/ directory> <out.mdl>   (the project root, the parent of that models/ directory, is copied along)
# runs the real resourcecompiler64.exe (the installed 2.9, from $S/we29/bin; WE_INSTALL=we28 takes 2.8.42) under Wine on a copy of the input.
# Rules the compiler never says:
#  - the input has to sit below a directory called "materials" (the texture encoder walks the path
#    upwards until it finds that name and never ends when there is none: 100 % CPU, no output),
#  - the model encoder does the same walk on the OUTPUT path, which therefore has to be below a models/ directory
#    (this script stages the output as <tmp>/out/models/<name> and copies it to the file you gave),
#  - -o is the output FILE, a directory ends with "result: 3" and nothing written.
# The input is staged as <tmp>/materials/<name> with its .tex-json next to it (the encoder reads the
# options from <name>.tex-json, a missing file means the defaults).
# WE_COMPILE_ARGS adds switches (e.g. -nolz4 for tex); WE_COMPILE_SUBDIR=<dir> stages the input in materials/<dir>/; WE_COMPILE_SIBLINGS=1 also stages the other files of the input's
# directory (variant images, image sequence frames named in the options file).
# WE_COMPILE_CWD_ROOT=1 runs the model encoder with the staged project root as its working directory (relative texture paths of clipping masks).
# WE_COMPILE_TRACE=<blocks.txt> records which basic blocks the compiler reaches, one file per run in <blocks.txt>.hits/ (block_trace.c;
# block_coverage.py makes the list and sums the runs up).
# Console tool, no display needed; Wine is kept off the desktop session like the other we_*.sh scripts.
ulimit -c 0
TOOLS=$(cd "$(dirname "$0")" && pwd)
S=${WE_LIVE_DIR:-$HOME/.local/share/we_live}
[ -x /usr/lib/wine/wine64 ] && SYS_WINE=/usr/lib/wine/wine64 || SYS_WINE=$(command -v wine64 || command -v wine)
WINE=${WE_WINE:-$SYS_WINE}
export WINEPREFIX=${WE_PREFIX:-$S/wineprefix} WINEDEBUG=${WE_WINEDEBUG:--all} DISPLAY=
unset WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS; export XDG_RUNTIME_DIR=$S/run
export WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree,mshtml=d"
MODE=$1; IN=$2; OUT=$3; OPTS=$4; EXTRA=${WE_COMPILE_ARGS:-}
# the compiler runs in the install's bin/, a relative list would be looked for there
[ -n "$WE_COMPILE_TRACE" ] && WE_COMPILE_TRACE=$(realpath -m "$WE_COMPILE_TRACE")
[ -n "$MODE" ] && [ -f "$IN" ] && [ -n "$OUT" ] || { sed -n 2,5p "$0" | cut -c3-; exit 2; }
T=$(mktemp -d)
# WE_COMPILE_KEEP=1 keeps the staged project (the compiler may write files next to the input) and prints where it is
if [ -n "$WE_COMPILE_KEEP" ]; then echo "staged in $T" >&2; else trap 'rm -rf "$T"' EXIT; fi
NAME=$(basename "$IN")
if [ "$MODE" = mdl ]; then
	D=$(dirname "$(realpath "$IN")")
	while [ "$D" != / ] && [ "$(basename "$D")" != models ]; do D=$(dirname "$D"); done
	[ "$D" = / ] && { echo "the input has to be below a models/ directory" >&2; exit 2; }
	ROOT=$(dirname "$D")
	cp -r "$ROOT" "$T/root"
	STAGED="$T/root/$(realpath "$IN" | sed "s|^$ROOT/||")"
else
	M="$T/materials${WE_COMPILE_SUBDIR:+/$WE_COMPILE_SUBDIR}"
	mkdir -p "$M"
	[ -n "$WE_COMPILE_SIBLINGS" ] && cp -r "$(dirname "$IN")"/. "$M/"
	cp "$IN" "$M/$NAME"
	[ -n "$OPTS" ] && cp "$OPTS" "$M/${NAME%.*}.tex-json"
	[ -f "${IN%.*}.tex-json" ] && [ -z "$OPTS" ] && cp "${IN%.*}.tex-json" "$M/${NAME%.*}.tex-json"
	STAGED="$M/$NAME"
fi
win() { echo "Z:$(realpath -m "$1")" | tr '/' '\\'; }
OUTABS=$(realpath -m "$OUT")
mkdir -p "$(dirname "$OUTABS")"
REALOUT=$OUTABS
# an output of an earlier run must not pass for this one's
rm -f "$REALOUT"
if [ "$MODE" = mdl ]; then
	mkdir -p "$T/out/models"
	OUTABS="$T/out/models/$(basename "$OUT")"
fi
if [ -n "$WE_COMPILE_CWD_ROOT" ] && [ "$MODE" = mdl ]; then
	EXE=$(win "$S/${WE_INSTALL:-we29}/bin/resourcecompiler64.exe")
	cd "$T/root" || exit 1
else
	EXE=resourcecompiler64.exe
	cd "$S/${WE_INSTALL:-we29}/bin" || exit 1
fi
TRACE=()
if [ -n "$WE_COMPILE_TRACE" ]; then
	if [ ! "$S/block_trace.exe" -nt "$TOOLS/block_trace.c" ]; then
		# put in place in one step, several runs may start at once
		python3 -m ziglang cc -target x86_64-windows-gnu -O2 -municode -o "$T/block_trace.exe" "$TOOLS/block_trace.c" \
			&& mv -f "$T/block_trace.exe" "$S/block_trace.exe" || exit 1
	fi
	mkdir -p "$WE_COMPILE_TRACE.hits"
	EXE=$(win "$S/${WE_INSTALL:-we29}/bin/resourcecompiler64.exe")
	TRACE=("$(win "$S/block_trace.exe")" "$(win "$WE_COMPILE_TRACE")" "$(win "$WE_COMPILE_TRACE.hits/$(basename "$T").txt")")
fi
# through files: Wine's services keep the caller's pipe open for seconds after the compiler is done
timeout "${WE_COMPILE_TIMEOUT:-60}" "$WINE" "${TRACE[@]}" "$EXE" -$MODE -i "$(win "$STAGED")" -o "$(win "$OUTABS")" $EXTRA > "$T/stdout" 2> "$T/stderr"
RC=$?
cat "$T/stdout"; cat "$T/stderr" >&2
[ "$REALOUT" != "$OUTABS" ] && [ -f "$OUTABS" ] && cp "$OUTABS" "$REALOUT"
[ -f "$REALOUT" ] || { echo "no output written (exit $RC)" >&2; exit 1; }
exit 0

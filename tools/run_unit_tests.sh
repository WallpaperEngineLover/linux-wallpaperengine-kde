#!/bin/bash
# Builds the Catch2 `tests` target and runs it with no display, a private runtime dir and no core dumps.
# usage: tools/run_unit_tests.sh [--build-dir <dir>] [--jobs <n>] [--no-build] [--shards <n>] [-- <Catch2 arguments>]
# --shards runs that many parts side by side (one seed for all: Catch2 shuffles by the time otherwise and parts overlap).
# -- --rng-seed <n> repeats the order of an earlier run, which prints its seed at the start.
# Exit status is the test binary's (or the build's), so a release prep can gate on it.

set -u

root=$(cd "$(dirname "$0")/.." && pwd)
build="$root/build"
jobs=$(( $(nproc) > 4 ? 4 : $(nproc) ))
compile=1
shards=1

while [ $# -gt 0 ]; do
    case "$1" in
        --build-dir) build=$(realpath -m "$2"); shift 2 ;;
        --jobs) jobs=$2; shift 2 ;;
        --no-build) compile=0; shift ;;
        --shards) shards=$2; shift 2 ;;
        --) shift; break ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ "$compile" = 1 ]; then
    if ! grep -qs '^BUILD_TESTING:.*=\(1\|ON\)$' "$build/CMakeCache.txt"; then
        # an existing tree keeps its editor
        editor=()
        [ -e "$build/CMakeCache.txt" ] || editor=(-DLWE_DISABLE_EDITOR=ON)
        cmake -S "$root" -B "$build" -DBUILD_TESTING=1 "${editor[@]}" || exit 1
    fi

    nice cmake --build "$build" --target tests -j "$jobs" || { echo "unit tests: BUILD FAILED"; exit 1; }
fi

binary="$build/output/tests"

if [ ! -x "$binary" ]; then
    echo "unit tests: $binary does not exist" >&2
    exit 1
fi

runtime=$(mktemp -d)
pids=()
# background jobs ignore Ctrl-C, the parts have to be ended by hand
trap 'kill "${pids[@]}" 2>/dev/null; rm -rf "$runtime"' EXIT
trap 'exit 130' INT TERM
chmod 700 "$runtime"
ulimit -c 0

# Catch2 refuses an option that comes twice
seed=(--rng-seed "$RANDOM")
case " $* " in *" --rng-seed"*) seed=() ;; esac
status=0
ran=0

for ((i = 0; i < shards; i++)); do
    mkdir -m 700 "$runtime/$i"
    (cd "$build/output" && exec env -u DISPLAY -u WAYLAND_DISPLAY -u WAYLAND_SOCKET -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$runtime/$i" timeout 1800 "$binary" \
        "${seed[@]}" --shard-count "$shards" --shard-index "$i" "$@") > "$runtime/$i.log" 2>&1 &
    pids+=($!)
done

for ((i = 0; i < shards; i++)); do
    code=0
    wait "${pids[$i]}" || code=$?
    cat "$runtime/$i.log"
    # 2: this part got none of the chosen tests
    [ $code -eq 2 ] && continue
    ran=1
    [ $code -eq 0 ] || status=$code
done

pids=()
[ $ran = 1 ] || status=2

if [ $status -eq 0 ]; then
    echo "unit tests: PASS"
else
    echo "unit tests: FAIL (exit $status)"
fi

exit $status

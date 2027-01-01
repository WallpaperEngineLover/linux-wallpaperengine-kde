#!/bin/bash
# The sanitizer part of a release prep (tools/linuxvm/RELEASE_TESTING.md): AddressSanitizer + UndefinedBehaviorSanitizer + LeakSanitizer
# and ThreadSanitizer builds, the unit tests on both, every scenario and the hotswap rounds under both, and the editor's
# corrupt-project check on the ASan editor. One job at a time, 4 compile jobs; each step prints one line, details in <out dir>.
#
# usage: tools/release_sanitizers.sh [out dir]      (default build/release-sanitizers)
# LWE_WORKSHOP_DIR / LWE_ASSETS_DIR point at the library, LWE_RA_ITEMS=scenario=item,... replaces scenario items the library lacks
# (see runtime_analysis.py). Exit status is the number of failed steps, a run with sanitizer reports or a scenario that was skipped or
# ended badly counts as one.
set -u
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
out=${1:-$root/build/release-sanitizers}
supp=$root/tools/runtime_analysis
qt=$HOME/.local/share/qt6-dev/root/usr
failed=0
mkdir -p "$out"
cd "$root" || exit 1

step () {
    local name=$1
    shift
    "$@" > "$out/$name.log" 2>&1
    local rc=$?
    [ $rc = 0 ] || failed=$((failed + 1))
    echo "$name rc=$rc ($out/$name.log)"
}

# UBSan writes into the engine's own log, not a report file
reports () {
    local files lines
    files=$(find "$1" -name "$2.*" -type f 2> /dev/null | wc -l)
    lines=$(cat $(find "$1" -name engine.log -type f 2> /dev/null) /dev/null | grep -cE 'runtime error:|ERROR: (Address|Leak)Sanitizer|WARNING: ThreadSanitizer')
    echo $((files + lines))
}

# the ScriptLimits test asks for 2^61 bytes on purpose and expects a refusal, the sanitizers abort on that by default
step asan-build nice -n 19 python3 tools/runtime_analysis.py build asan -j 4
# the build above reconfigures build-asan with the editor off
step asan-editor-configure nice -n 19 cmake -S . -B build-asan -DLWE_DISABLE_EDITOR=OFF -DCMAKE_PREFIX_PATH=$qt
step asan-editor-build nice -n 19 cmake --build build-asan --target lwe-editor lwe-editor-tool -j 4
ASAN_OPTIONS=allocator_may_return_null=1 step asan-tests nice -n 19 tools/run_unit_tests.sh --build-dir build-asan --jobs 4
step asan-run nice -n 19 python3 tools/runtime_analysis.py run asan -o "$out/asan-run"
step asan-swap nice -n 19 python3 tools/runtime_analysis.py swap asan -o "$out/asan-swap"
ASAN_OPTIONS=detect_leaks=0:allocator_may_return_null=1 step asan-editor-corrupt nice -n 19 python3 tools/check_editor_corrupt.py \
    build-asan/output/lwe-editor --engine build-asan/output/linux-wallpaperengine

step tsan-build nice -n 19 python3 tools/runtime_analysis.py build tsan -j 4
TSAN_OPTIONS="suppressions=$supp/tsan.supp:allocator_may_return_null=1:second_deadlock_stack=1" step tsan-tests nice -n 19 \
    tools/run_unit_tests.sh --build-dir build-tsan --jobs 4
step tsan-run nice -n 19 python3 tools/runtime_analysis.py run tsan -o "$out/tsan-run"
step tsan-swap nice -n 19 python3 tools/runtime_analysis.py swap tsan -o "$out/tsan-swap"

for run in asan-run asan-swap tsan-run tsan-swap; do
    count=$(reports "$out/$run" "${run%-*}")
    echo "sanitizer reports of $run: $count"
    bad=$(grep -E "SKIP|exit=-?[1-9]|failed-swaps=[1-9]|WATCHDOG|ENDED-EARLY" "$out/$run/summary.txt" 2> /dev/null)
    [ -s "$out/$run/summary.txt" ] || bad="$run wrote no summary"
    [ -z "$bad" ] || echo "$bad"
    [ "$count" = 0 ] && [ -z "$bad" ] || failed=$((failed + 1))
done
echo "release sanitizers: $failed failed steps"
exit $failed

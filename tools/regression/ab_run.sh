#!/bin/bash
# usage: tools/regression/ab_run.sh [commit] [out dir]
# Builds <commit> (default HEAD) in its own folder (git archive, the working tree's src/External, the main build's CEF
# download linked in), renders the scene library with it and with the working tree's build/output, both on the GPU with a
# fixed timestep, and compares the two runs: the answer to "did this uncommitted work change what a scene looks like".
# Don't rebuild build/output while it runs (the renders load its libraries). LWE_WORKSHOP_DIR / LWE_ASSETS_DIR as for
# regress.py. The base build is kept in $LWE_AB_DIR (default ~/.local/share/lwe-ab) and reused when the commit is the same.
# JOBS renders at a time (3). Exit status 1 when the comparison finds a regression.
set -eo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
commit=${1:-HEAD}
out=${2:-${TMPDIR:-/tmp}/lwe-ab-run}
ab=${LWE_AB_DIR:-$HOME/.local/share/lwe-ab}
full=$(git -C "$root" rev-parse "$commit")

if [ "$(cat "$ab/commit" 2>/dev/null)" != "$full" ] || [ ! -x "$ab/build/output/linux-wallpaperengine" ]; then
    if [ ! -e "$ab/commit" ] && { [ -e "$ab/src" ] || [ -e "$ab/build" ]; }; then
        echo "$ab has a src or build folder this script did not make, set LWE_AB_DIR to another folder" >&2
        exit 1
    fi
    mkdir -p "$ab"
    # empty until the build is done: a build that fails halfway must not pass for the commit before it
    : > "$ab/commit"
    rm -rf "${ab:?}/src" "${ab:?}/build"
    mkdir -p "$ab/src" "$ab/build"
    git -C "$root" archive "$full" | tar -x -C "$ab/src"
    cp -a "$root/src/External/." "$ab/src/src/External/"
    ln -s "$root/build/cef" "$ab/build/cef"
    (cd "$ab/build" && cmake -S "$ab/src" -B . -DCMAKE_BUILD_TYPE=Release -DLWE_DISABLE_EDITOR=ON -DBUILD_TESTING=OFF > cmake.log 2>&1 \
        && make -j"$(nproc)" > make.log 2>&1)
    echo "$full" > "$ab/commit"
fi

rm -rf "${out:?}/base" "${out:?}/new" "${out:?}/report"
mkdir -p "$out"
jobs=${JOBS:-3}
python3 "$root/tools/regression/regress.py" run "$ab/build/output/linux-wallpaperengine" "$out/base" --gpu --jobs "$jobs" --video-jobs 1 --repeat 2 > "$out/base.log" 2>&1
python3 "$root/tools/regression/regress.py" run "$root/build/output/linux-wallpaperengine" "$out/new" --gpu --jobs "$jobs" --video-jobs 1 > "$out/new.log" 2>&1
python3 "$root/tools/regression/regress.py" compare "$out/base" "$out/new" --report "$out/report" | tee "$out/compare.log"

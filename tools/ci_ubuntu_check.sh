#!/usr/bin/env bash
# The GitHub workflows' `tests` (tests.yml) and `build` (cmake.yml) jobs on this machine: Ubuntu's gcc and its own libnode (24.04 had
# gcc 13 and V8 10.2 without Iterator helpers) are not what a Fedora host builds against, so the unit tests can pass here and
# fail in CI (AutoWeights pins and Iterator.concat did on the release candidate). The jobs' own apt packages go into a
# copy of distro-rootfs/ubuntu-<release>, the build runs under proot and the unit tests start the way the workflow starts them
# (from the repository root). Run it with the other build variants of a release prep, before the candidate is built.
#
# Usage:
#   tools/ci_ubuntu_check.sh --setup tests|build    make the rootfs of a job (packages read from the workflow file), once
#   tools/ci_ubuntu_check.sh tests                  the tests job: Release, editor off, `tests` target, then build/output/tests
#   tools/ci_ubuntu_check.sh build [type:variant]...  the build job's matrix, build only; default Release:kde Release:generic Debug:kde
# UBUNTU=24.04 runs the same job on another release (rootfs and build trees are named after it, default 26.04 like the workflow).
# Build trees: build-ubuntu-<release>-tests and build-ubuntu-<release>-<type>-<variant>, logs in <tree>/configure.log and build.log, CEF comes
# from the main build tree (hard links, nothing is downloaded), ccache lives in ~/.cache/lwe-ubuntu-ccache. JOBS sets the
# parallelism (default 4), exit code 0 when everything built and the tests passed. Four test cases are left out because they
# cannot pass under proot (a Unix socket path that long, files owned by another user, names of 255 bytes), everything else runs as in the workflow.
# On 26.04 the setup enables apt's amd64v3 variants and reinstalls everything as v3 builds, like the GitHub runner does (ARCH_VARIANT=none
# leaves it out): the v3 g++ defaults to -march=x86-64-v3, which fuses multiply adds in code that has no -march of its own.
# PROOT points at the proot binary (default: proot on PATH, else ~/.local/share/arch-proot/proot).
set -u
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
ROOTFS_DIR=${ROOTFS_DIR:-$HOME/.local/share/distro-rootfs}
CCACHE_HOST=$HOME/.cache/lwe-ubuntu-ccache
JOBS=${JOBS:-4}
UBUNTU=${UBUNTU:-26.04}
export PROOT=${PROOT:-$(command -v proot || echo "$HOME/.local/share/arch-proot/proot")}

job_packages() {
    local workflow=cmake.yml
    [ "$1" = tests ] && workflow=tests.yml
    awk -v job="  $1:" '$0 == job { in_job = 1; next } in_job && /^  [a-z]/ { exit }
        in_job && /apt-get -y install/ { sub(/.*apt-get -y install /, ""); print; exit }' \
        "$ROOT/.github/workflows/$workflow"
}

if [ "${1:-}" = --setup ]; then
    job=${2:-}
    case $job in tests | build) ;; *) echo "usage: $0 --setup tests|build"; exit 2 ;; esac
    rootfs=$ROOTFS_DIR/ubuntu-$UBUNTU-ci-$job
    { [ -d "$ROOTFS_DIR/ubuntu-$UBUNTU" ] && [ ! -e "$ROOTFS_DIR/ubuntu-$UBUNTU/.fetching" ]; } || { echo "no $ROOTFS_DIR/ubuntu-$UBUNTU, tools/distro_rootfs.sh fetch ubuntu:$UBUNTU it first"; exit 1; }
    [ -d "$rootfs" ] || cp -a "$ROOTFS_DIR/ubuntu-$UBUNTU" "$rootfs"
    packages=$(job_packages "$job")
    [ -n "$packages" ] || { echo "cannot find the $job job's packages in the workflow"; exit 1; }
    variant=${ARCH_VARIANT:-amd64v3}
    [ "$UBUNTU" = 24.04 ] && variant=none
    variants=""
    [ "$variant" != none ] && variants="echo 'APT::Architecture-Variants \"$variant\";' > /etc/apt/apt.conf.d/99variants;"
    reinstall=""
    [ "$variant" != none ] && reinstall="apt-get -y install --reinstall \$(dpkg -l | awk '/^ii/ {print \$2}' | sed 's/:amd64//' | tr '\\n' ' ') >/dev/null &&"
    "$ROOT/tools/distro_rootfs.sh" run "$rootfs" bash -c \
        "export DEBIAN_FRONTEND=noninteractive; $variants apt-get update >/dev/null && apt-get -y install build-essential cmake ccache git pkg-config ca-certificates curl python3 $packages && $reinstall g++ --version | head -1 && { echo | c++ -x c++ -dM -E - | grep -c __FMA__ | sed 's/^/default target has FMA: /'; }"
    exit $?
fi

job=${1:-}
case $job in tests | build) shift ;; *) echo "usage: $0 [--setup] tests|build [type:variant]..."; exit 2 ;; esac
rootfs=$ROOTFS_DIR/ubuntu-$UBUNTU-ci-$job
[ -d "$rootfs" ] || { echo "FAIL ubuntu $job job: no $rootfs, run tools/ci_ubuntu_check.sh --setup $job first"; exit 1; }
mkdir -p "$CCACHE_HOST"

run_in_rootfs() {
    BINDS="-b $ROOT:/src -b $1:/build -b $CCACHE_HOST:/ccache ${EXTRA_BINDS:-}" "$ROOT/tools/distro_rootfs.sh" run "$rootfs" ${3:-} bash -c "export CCACHE_DIR=/ccache; $2"
}

prepare_tree() {
    mkdir -p "$1"
    if [ ! -e "$1/cef" ] && [ -d "$ROOT/build/cef" ]; then
        cp -al "$ROOT/build/cef" "$1/cef" 2>/dev/null || cp -a "$ROOT/build/cef" "$1/cef"
    fi
}

launcher="-D CMAKE_C_COMPILER_LAUNCHER=ccache -D CMAKE_CXX_COMPILER_LAUNCHER=ccache"
status=0

if [ "$job" = tests ]; then
    dir=$ROOT/build-ubuntu-$UBUNTU-tests
    prepare_tree "$dir"
    label="ubuntu $UBUNTU tests job ($(basename "$rootfs"), gcc and libnode of the archive)"
    run_in_rootfs "$dir" "cmake -S /src -B /build -DCMAKE_BUILD_TYPE=Release -DLWE_DISABLE_EDITOR=ON -DBUILD_TESTING=1 $launcher > /build/configure.log 2>&1 &&
        cmake --build /build --config Release --target tests -j $JOBS > /build/build.log 2>&1"
    if [ $? -ne 0 ]; then
        echo "FAIL $label: build, see $dir/configure.log and $dir/build.log"
        grep -m5 'error:' "$dir/build.log" 2>/dev/null | cut -c1-240
        exit 1
    fi
    runtime=$(mktemp -d -p /tmp lwe-ci.XXXXXX)
    trap 'rm -rf "$runtime"' EXIT
    echo '~"Hyprland socket without the signature*" ~"Files that really belong to someone else*" ~"writeFileAtomic writes a file with the longest name*" ~"a video is exported with the pictures its properties show"' > "$runtime/spec"
    EXTRA_BINDS="-b $runtime:/xdg" run_in_rootfs "$dir" "ulimit -c 0; export XDG_RUNTIME_DIR=/xdg; cd /src &&
        env -u DISPLAY -u WAYLAND_DISPLAY -u WAYLAND_SOCKET -u DBUS_SESSION_BUS_ADDRESS timeout 1800 /build/output/tests \"\$(cat /xdg/spec)\" > /build/tests.log 2>&1" -u
    if [ $? -eq 0 ]; then
        echo "PASS $label: $(grep -E 'All tests passed' "$dir/tests.log" | head -1)"
    else
        echo "FAIL $label: $(grep -E '^test cases:' "$dir/tests.log" | head -1), see $dir/tests.log"
        grep -E 'FAILED:|^  REQUIRE|^  CHECK|^  [0-9]+ \(' "$dir/tests.log" | head -12 | cut -c1-220
        status=1
    fi
    exit $status
fi

variants=("$@")
[ ${#variants[@]} -gt 0 ] || variants=(Release:kde Release:generic Debug:kde)
for spec in "${variants[@]}"; do
    type=${spec%%:*}
    variant=${spec##*:}
    disable_kde=OFF
    [ "$variant" = generic ] && disable_kde=ON
    dir=$ROOT/build-ubuntu-$UBUNTU-$type-$variant
    prepare_tree "$dir"
    label="ubuntu $UBUNTU build job $type $variant"
    run_in_rootfs "$dir" "cmake -S /src -B /build -DCMAKE_BUILD_TYPE=$type -DDISABLE_KDE_FEATURES=$disable_kde $launcher > /build/configure.log 2>&1 &&
        cmake --build /build --config $type -j $JOBS > /build/build.log 2>&1"
    if [ $? -eq 0 ]; then
        echo "PASS $label: built"
    else
        echo "FAIL $label: see $dir/configure.log and $dir/build.log"
        grep -m5 'error:' "$dir/build.log" 2>/dev/null | cut -c1-240
        status=1
    fi
done
exit $status

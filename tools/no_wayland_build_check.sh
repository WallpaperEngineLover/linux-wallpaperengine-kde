#!/usr/bin/env bash
# Configures, builds and links the engine as if Wayland was not installed (build-nowayland): a pkg-config wrapper says
# no to wayland-cursor / wayland-protocols / wayland-egl, so WAYLAND_SUPPORT_FOUND stays off, and with it ENABLE_WAYLAND,
# ENABLE_KDE_FEATURES and LWE_KWIN_DPMS. Then runs the unit tests of that build. Part of the build variants of a release prep
# (DISABLE_KDE_FEATURES, clang_build_check.sh, size_options_check.sh).
#
# Usage: tools/no_wayland_build_check.sh [jobs]    (default 3)
# Exit code 0 when it built and the unit tests passed. CEF comes from the main build tree (hard links).
set -u
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
dir=$ROOT/build-nowayland
jobs=${1:-3}

mkdir -p "$dir"
if [ ! -e "$dir/cef" ] && [ -d "$ROOT/build/cef" ]; then
    cp -al "$ROOT/build/cef" "$dir/cef" 2>/dev/null || cp -a "$ROOT/build/cef" "$dir/cef"
fi

cat > "$dir/pkg-config-no-wayland" <<'WRAP'
#!/usr/bin/env bash
for argument in "$@"; do
    case "$argument" in
        wayland-*|egl) exit 1 ;;
    esac
done
exec pkg-config "$@"
WRAP
chmod +x "$dir/pkg-config-no-wayland"

cmake -S "$ROOT" -B "$dir" -DCMAKE_BUILD_TYPE=Release -DLWE_DISABLE_EDITOR=ON -DBUILD_TESTING=1 \
    -DPKG_CONFIG_EXECUTABLE="$dir/pkg-config-no-wayland" > "$dir/configure.log" 2>&1 \
    || { echo "FAIL no-wayland configure: see $dir/configure.log"; tail -5 "$dir/configure.log"; exit 1; }

if grep -q 'WAYLAND_SUPPORT_FOUND:INTERNAL=1\|Wayland support' "$dir/configure.log" "$dir/CMakeCache.txt" 2>/dev/null; then
    grep -m3 'WAYLAND_SUPPORT_FOUND' "$dir/CMakeCache.txt"
fi

nice cmake --build "$dir" -j "$jobs" --target linux-wallpaperengine linux-wallpaperengine-web-helper tests \
    > "$dir/build.log" 2>&1 \
    || { echo "FAIL no-wayland build: see $dir/build.log"; grep -m8 'error' "$dir/build.log" | cut -c1-240; exit 1; }

"$ROOT/tools/run_unit_tests.sh" --build-dir "$dir" --no-build > "$dir/unit_tests.log" 2>&1
status=$?
tail -3 "$dir/unit_tests.log"
exit $status

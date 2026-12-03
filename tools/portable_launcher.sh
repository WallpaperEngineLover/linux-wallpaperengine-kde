#!/bin/sh
# linux-wallpaperengine and lwe-editor of the portable release (tools/package_release.sh --portable). Starts the
# program (`<name>.bin` next to this script, the editor is a copy of it named lwe-editor) with the bundled
# lib/fallback/<soname> copies on the library path, only for sonames the system doesn't have (libva and its display
# libraries all together when one of them is missing).
#
# --check-libraries prints `ldd -r` of the program (and for the engine the web helper) with that path and exits.
self=$(readlink -f "$0")
here=$(dirname "$self")
program="$here/$(basename "$self").bin"

is_elf64() {
    [ "$(od -An -j4 -N1 -tu1 "$1" 2>/dev/null | tr -d ' ')" = 2 ]
}

system_has() {
    for ldconfig in /sbin/ldconfig /usr/sbin/ldconfig /usr/bin/ldconfig; do
        if [ -x "$ldconfig" ]; then
            "$ldconfig" -p 2>/dev/null | grep -q "^[[:space:]]*$1 (.*x86-64" && return 0
            break
        fi
    done
    for libdir in /lib64 /usr/lib64 /lib/x86_64-linux-gnu /usr/lib/x86_64-linux-gnu /usr/lib /lib; do
        is_elf64 "$libdir/$1" && return 0
    done
    return 1
}

# libva and its display backends have to come from the same build: a bundled libva-wayland next to the system's libva
# (Ubuntu GNOME ships libva without it) crashes in vaInitialize, so one missing member brings the whole family
va_missing=
for dir in "$here"/lib/fallback/libva*/; do
    [ -d "$dir" ] && ! system_has "$(basename "$dir")" && va_missing=1
done

fallback=
for dir in "$here"/lib/fallback/*/; do
    [ -d "$dir" ] || continue
    soname=$(basename "$dir")
    case "$soname" in
        libva.so.*|libva-*.so.*) [ -n "$va_missing" ] && fallback="$fallback:${dir%/}" ;;
        *) system_has "$soname" || fallback="$fallback:${dir%/}" ;;
    esac
done
if [ -n "$fallback" ]; then
    LD_LIBRARY_PATH="${LD_LIBRARY_PATH:+$LD_LIBRARY_PATH}$fallback"
    LD_LIBRARY_PATH="${LD_LIBRARY_PATH#:}"
    export LD_LIBRARY_PATH
fi

if [ "$1" = --check-libraries ]; then
    helpers=
    if [ "$(basename "$self")" = linux-wallpaperengine ]; then
        for helper in "$here/linux-wallpaperengine-web-helper" "$here/linux-wallpaperengine-kwin-janitor"; do
            [ -e "$helper" ] && helpers="$helpers $helper"
        done
    fi
    # shellcheck disable=SC2086
    ldd -r "$program" $helpers
    exit
fi

exec "$program" "$@"

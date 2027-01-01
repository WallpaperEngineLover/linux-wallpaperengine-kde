#!/usr/bin/env bash
# Packs a finished build into a relocatable tarball: the binary, its library, the web helper, CEF's runtime files
# and the shared kissfft, found through the $ORIGIN runpath `cmake --install` sets. The dependencies' own tools,
# headers and static libs are left out.
#
# Usage:
#   tools/package_release.sh [--portable] <build-dir> <package-name> <output-dir>
#
# Writes <output-dir>/<package-name>.tar.gz with a single <package-name>/ folder inside.
#
# --portable also copies every shared library the binaries need into lib/, except system ones (glibc, GPU,
# display and audio clients, D-Bus, the GTK/NSS stack CEF loads). Build it on the oldest glibc it should run on
# (CI: Debian 12). Bundled libraries calling glibc functions newer than GLIBC_FLOOR (default 2.35) get them from
# tools/glibc_compat. The engine binary becomes linux-wallpaperengine.bin behind tools/portable_launcher.sh, which
# adds the lib/fallback copies the system lacks (all of libva when one of its libraries is missing). lib/SYSTEM_LIBS lists the sonames left to the system,
# tools/smoke_test_release.sh checks a tarball against a distribution.
set -euo pipefail

portable=0
if [ "${1:-}" = --portable ]; then
    portable=1
    shift
fi

tools_dir="$(dirname "$(realpath "$0")")"
build_dir="$(realpath "$1")"
name="$2"
out_dir="$(realpath -m "$3")"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

cmake --install "$build_dir" --prefix "$work/install" >/dev/null

pkg="$work/$name"
mkdir -p "$pkg"
cd "$work/install"
cp -a linux-wallpaperengine linux-wallpaperengine-web-helper liblinux-wallpaperengine-lib.so libcef.so libvk_swiftshader.so vk_swiftshader_icd.json chrome-sandbox icudtl.dat v8_context_snapshot.bin \
    ./*.pak locales gnome-shell-extension "$pkg/"

# CEF before 156 ships its own ANGLE libraries, newer builds link them into libcef.so
for lib in libEGL.so libGLESv2.so; do
    if [ -e "$lib" ]; then
        cp -a "$lib" "$pkg/"
    fi
done

# programs of ours next to the engine: Chromium's child processes, and (builds with the KDE integration) the one that
# unloads the engine's KWin scripts when it is killed
helpers=(linux-wallpaperengine-web-helper)
if [ -e linux-wallpaperengine-kwin-janitor ]; then
    cp -a linux-wallpaperengine-kwin-janitor "$pkg/"
    helpers+=(linux-wallpaperengine-kwin-janitor)
fi

# the wallpaper editor, missing in builds made with -DLWE_DISABLE_EDITOR=ON
editor=0
if [ -e lwe-editor ]; then
    editor=1
    cp -a lwe-editor "$pkg/"
fi

mkdir -p "$pkg/share/applications"
cp -a share/icons "$pkg/share/"
cp -a share/applications/linux-wallpaperengine.desktop "$pkg/share/applications/"
[ "$editor" = 1 ] && cp -a share/applications/lwe-editor.desktop "$pkg/share/applications/"

# GNUInstallDirs puts kissfft in lib64 on Fedora and lib elsewhere, the runpath covers both
kissfft=(lib*/libkissfft-float.so*)
if [ ! -e "${kissfft[0]}" ]; then
    echo "libkissfft-float.so not found in the install tree" >&2
    exit 1
fi
libdir="$(dirname "${kissfft[0]}")"
[ "$portable" = 1 ] && libdir=lib
mkdir -p "$pkg/$libdir"
cp -a "${kissfft[@]}" "$pkg/$libdir/"

# CEF ships libcef.so with debug symbols, 1.4 GB instead of about 220 MB
strip --strip-unneeded "$pkg/linux-wallpaperengine" "${helpers[@]/#/$pkg/}" \
    "$pkg/liblinux-wallpaperengine-lib.so" "$pkg/libcef.so"
[ "$editor" = 1 ] && strip --strip-unneeded "$pkg/lwe-editor"

if [ "$portable" = 1 ]; then
    system_libs=(
        'ld-linux-x86-64' 'libc' 'libm' 'libdl' 'libpthread' 'librt' 'libresolv' 'libutil' 'libanl' 'libmvec'
        'libBrokenLocale' 'libnsl' 'libstdc\+\+' 'libgcc_s'
        'libGL' 'libGLX' 'libGLdispatch' 'libEGL' 'libGLESv1_CM' 'libGLESv2' 'libgbm' 'libdrm.*'
        'libvulkan' 'libwayland-.*' 'libX11' 'libX11-xcb' 'libXau'
        'libXdmcp' 'libXext' 'libXrender' 'libXfixes' 'libXrandr' 'libXi' 'libXcursor' 'libXinerama' 'libXdamage'
        'libXcomposite' 'libXxf86vm' 'libxkbcommon' 'libxshmfence' 'libudev' 'libinput'
        'libevdev'
        # xcb extensions Mesa and cairo use
        'libxcb' 'libxcb-(dri2|dri3|present|sync|xfixes|randr|shm|glx|render|xinput|composite|damage)'
        # audio and IPC client libraries, they load plugins from system paths
        'libdbus-1' 'libsystemd' 'libcap'
        # what CEF and the system's GTK stack link themselves
        'libnss3' 'libnssutil3' 'libsmime3' 'libssl3' 'libnspr4' 'libplc4' 'libplds4' 'libcups' 'libatk-1\.0'
        'libatk-bridge-2\.0' 'libatspi' 'libpango.*' 'libcairo.*' 'libpixman-1' 'libgdk_pixbuf-2\.0' 'libgtk-3' 'libgdk-3'
        'libglib-2\.0' 'libgobject-2\.0' 'libgio-2\.0' 'libgmodule-2\.0' 'libgthread-2\.0' 'libffi' 'libpcre2-8'
        'libmount' 'libblkid' 'libselinux' 'libuuid' 'libz' 'libthai' 'libdatrie' 'libavahi-.*'
    )
    system_re="^($(IFS='|'; echo "${system_libs[*]}"))\.so(\..*)?$"
    # bundled but only used when the system lacks that soname, since system libraries may need their own newer
    # copy (GnuTLS and nettle). The launcher adds lib/fallback/<soname> for the missing ones, and every libva one when any
    # of them is missing
    fallback_libs=(
        'libnettle' 'libhogweed' 'libgnutls' 'libtasn1' 'libidn2' 'libunistring' 'libp11-kit' 'libgmp' 'libgcrypt'
        'libgpg-error' 'libssl' 'libcrypto' 'libbrotli(common|dec|enc)' 'liblzma' 'libzstd' 'liblz4' 'libbz2'
        'libexpat' 'libpng16' 'libfreetype' 'libfontconfig' 'libharfbuzz' 'libgraphite2' 'libfribidi' 'libxml2'
        'libkrb5.*' 'libk5crypto' 'libcom_err' 'libgssapi_krb5' 'libkeyutils' 'libSM' 'libICE' 'libOpenGL'
        # a system may lack libva or one of its display libraries. The portable workflow builds a current one, Debian 12's
        # can't load newer system drivers
        'libva' 'libva-(drm|x11|wayland)'
        # libmpv links PipeWire and ALSA; a desktop on PulseAudio only (openSUSE XFCE) has no libpipewire and the engine did not
        # start, a minimal Debian XFCE no libasound.
        # The system's copy wins where there is one, it loads the system's plugins
        'libpipewire-0\.3' 'libasound'
        # Qt's string classes, a desktop without Qt has no 16 bit one
        'libpcre2-(16|32)'
        # the editor's xcb platform plugin links it; Arch and openSUSE XFCE ship libxkbcommon without it, so the editor did not start there
        'libxkbcommon-x11'
        # the same plugin links libxcb-xkb; Ubuntu 26.04's Wayland-only GNOME has no X11 client libraries
        'libxcb-xkb'
    )
    fallback_re="^($(IFS='|'; echo "${fallback_libs[*]}"))\.so(\..*)?$"

    mkdir -p "$pkg/lib/fallback"
    elves=("$pkg/linux-wallpaperengine" "${helpers[@]/#/$pkg/}" "$pkg/liblinux-wallpaperengine-lib.so"
        "$pkg"/lib/libkissfft-float.so*)
    plugins=()
    if [ "$editor" = 1 ]; then
        elves+=("$pkg/lwe-editor")
        # Qt's plugins (platforms, image formats, the Wayland pieces, the desktop portal theme) go to plugins/, found
        # through the qt.conf next to the program, never through the environment (the editor starts other Qt programs)
        qt_plugins=
        for qtpaths in qtpaths6 qtpaths-qt6 /usr/lib/qt6/bin/qtpaths6 /usr/lib64/qt6/bin/qtpaths6; do
            if command -v "$qtpaths" >/dev/null 2>&1; then
                qt_plugins="$("$qtpaths" --plugin-dir 2>/dev/null || true)"
                [ -d "$qt_plugins" ] && break
            fi
        done
        if [ ! -d "$qt_plugins" ]; then
            qt_core="$(ldd "$pkg/lwe-editor" | awk '$1 ~ /^libQt6Core\.so/ { print $3; exit }')"
            for qt_plugins in "$(dirname "$qt_core")"/qt6/plugins "$(dirname "$qt_core")"/../plugins; do
                [ -d "$qt_plugins" ] && break
            done
        fi
        [ -d "$qt_plugins" ] || { echo "the Qt 6 plugin folder was not found" >&2; exit 1; }
        # only what a desktop needs: not the embedded and remote platforms, the virtual keyboard or the SVG pieces, each
        # of which would pull more of Qt (Quick, QML, Svg) into the tarball
        wanted=(
            'platforms/libqxcb.so' 'platforms/libqwayland*.so' 'platforms/libqoffscreen.so'
            'imageformats/libqjpeg.so' 'imageformats/libqgif.so' 'imageformats/libqwebp.so' 'imageformats/libqico.so'
            'platforminputcontexts/libcomposeplatforminputcontextplugin.so'
            'platforminputcontexts/libibusplatforminputcontextplugin.so'
            'platforminputcontexts/libfcitx5platforminputcontextplugin.so'
            'platformthemes/libqxdgdesktopportal.so'
            'xcbglintegrations/*.so' 'wayland-decoration-client/*.so' 'wayland-graphics-integration-client/*.so'
            'wayland-shell-integration/*.so'
        )
        for pattern in "${wanted[@]}"; do
            for plugin in "$qt_plugins"/$pattern; do
                [ -e "$plugin" ] || continue
                kind="$(basename "$(dirname "$plugin")")"
                mkdir -p "$pkg/plugins/$kind"
                cp -L "$plugin" "$pkg/plugins/$kind/"
                plugins+=("$pkg/plugins/$kind/$(basename "$plugin")")
            done
        done
        [ -e "$pkg/plugins/platforms/libqxcb.so" ] || { echo "Qt's xcb platform plugin is missing" >&2; exit 1; }
        chmod u+w "${plugins[@]}"
        elves+=("${plugins[@]}")
        printf '[Paths]\nPlugins = plugins\n' >"$pkg/qt.conf"
    fi
    declare -A seen=()
    : >"$work/system"
    while [ "${#elves[@]}" -gt 0 ]; do
        elf="${elves[0]}"
        elves=("${elves[@]:1}")
        while read -r soname path; do
            [ -n "${seen[$soname]:-}" ] && continue
            seen[$soname]=1
            if [[ "$soname" =~ $system_re ]] || [ "$soname" = libcef.so ]; then
                echo "$soname" >>"$work/system"
                continue
            fi
            [ -e "$pkg/lib/$soname" ] || [[ "$path" == "$pkg"/* ]] && continue
            if [ "$path" = "not" ]; then
                echo "$elf needs $soname, which is not installed on the build system" >&2
                exit 1
            fi
            dest="$pkg/lib/$soname"
            if [[ "$soname" =~ $fallback_re ]]; then
                mkdir -p "$pkg/lib/fallback/$soname"
                dest="$pkg/lib/fallback/$soname/$soname"
            fi
            cp -L "$path" "$dest"
            chmod u+w "$dest"
            elves+=("$dest")
        done < <(LD_LIBRARY_PATH="$pkg:$pkg/lib:$(find "$pkg/lib/fallback" -mindepth 1 -type d | paste -sd:)" ldd "$elf" |
            awk '$2 == "=>" { print $1, $3 }')
    done
    # libxkbcommon-x11 has to run against the libxkbcommon it was built with (a newer system one crashed it in xkb_state_update_mask on
    # Arch XFCE): where the launcher uses the fallback copy of the x11 library it gets the matching base library from the same folder
    if [ -d "$pkg/lib/fallback/libxkbcommon-x11.so.0" ]; then
        xkb_base=$(ldd "$pkg/lib/fallback/libxkbcommon-x11.so.0/libxkbcommon-x11.so.0" | awk '$1 == "libxkbcommon.so.0" { print $3 }')
        [ -n "$xkb_base" ] || { echo "libxkbcommon.so.0 not found for the bundled libxkbcommon-x11" >&2; exit 1; }
        cp -L "$xkb_base" "$pkg/lib/fallback/libxkbcommon-x11.so.0/libxkbcommon.so.0"
        chmod u+w "$pkg/lib/fallback/libxkbcommon-x11.so.0/libxkbcommon.so.0"
    fi
    mapfile -t bundled < <(find "$pkg/lib" -name '*.so*' -type f)

    command -v patchelf >/dev/null || { echo "--portable needs patchelf" >&2; exit 1; }
    # before patchelf, strip can break what patchelf moved around
    strip --strip-unneeded "${bundled[@]}" "${plugins[@]}" 2>/dev/null || true

    floor="${GLIBC_FLOOR:-2.35}"
    compat=liblwe-glibc-compat.so
    gcc -shared -fPIC -O2 -o "$pkg/lib/$compat" "$tools_dir/glibc_compat/lwe_glibc_compat.c"
    provided=$(nm -D --defined-only "$pkg/lib/$compat" | awk '$2 == "T" { print $3 }' | paste -sd,)
    python3 "$tools_dir/glibc_compat/retarget_glibc_versions.py" "$floor" "$provided" "${bundled[@]}" >/dev/null
    for f in "${bundled[@]}"; do
        # not piped into grep -q: it closes the pipe at the first match, which pipefail takes for no match
        undefined="$(nm -D --undefined-only "$f" | awk '{ print $2 }' | sed 's/@.*//')"
        if grep -qxF -f <(tr , '\n' <<<"$provided") <<<"$undefined"; then
            patchelf --add-needed "$compat" "$f"
        fi
    done

    for f in "${bundled[@]}"; do
        case "$f" in
            "$pkg"/lib/fallback/*) patchelf --set-rpath '$ORIGIN/../..' "$f" ;;
            *) patchelf --set-rpath '$ORIGIN' "$f" ;;
        esac
    done
    for f in linux-wallpaperengine "${helpers[@]}" liblinux-wallpaperengine-lib.so; do
        patchelf --set-rpath '$ORIGIN:$ORIGIN/lib' "$pkg/$f"
    done
    if [ "$editor" = 1 ]; then
        patchelf --set-rpath '$ORIGIN:$ORIGIN/lib' "$pkg/lwe-editor"
        for f in "${plugins[@]}"; do
            patchelf --set-rpath '$ORIGIN/../../lib' "$f"
        done
    fi
    sort -u "$work/system" | grep -v '^libcef.so$' >"$pkg/lib/SYSTEM_LIBS"

    mv "$pkg/linux-wallpaperengine" "$pkg/linux-wallpaperengine.bin"
    cp "$tools_dir/portable_launcher.sh" "$pkg/linux-wallpaperengine"
    chmod 755 "$pkg/linux-wallpaperengine"
    if [ "$editor" = 1 ]; then
        mv "$pkg/lwe-editor" "$pkg/lwe-editor.bin"
        cp "$tools_dir/portable_launcher.sh" "$pkg/lwe-editor"
        chmod 755 "$pkg/lwe-editor"
    fi

    binaries=(\( -name '*.so*' -o -name '*.bin' -o -name '*-helper' -o -name '*-janitor' \))
    glibc=$(find "$pkg" -maxdepth 4 -type f "${binaries[@]}" -exec objdump -T {} + 2>/dev/null | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1 || true)
    echo "Bundled $(find "$pkg/lib" -name '*.so*' -type f | wc -l) libraries, needs $glibc"
    if [ "$(printf '%s\n' "${glibc#GLIBC_}" "$floor" | sort -V | tail -1)" != "$floor" ]; then
        echo "needs a newer glibc than $floor:" >&2
        find "$pkg" -maxdepth 4 -type f "${binaries[@]}" -exec sh -c \
            'objdump -T "$1" | grep -q "($2)" && echo "  $1"' _ {} "$glibc" \; >&2
        exit 1
    fi
    echo "${glibc#GLIBC_}" >"$pkg/lib/GLIBC_VERSION"
fi

mkdir -p "$out_dir"
tar -czf "$out_dir/$name.tar.gz" -C "$work" "$name"
echo "Wrote $out_dir/$name.tar.gz"

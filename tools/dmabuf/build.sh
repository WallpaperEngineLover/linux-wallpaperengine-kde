#!/bin/bash
# builds tools/dmabuf/dmabuf_probe next to the script (needs EGL and GL development headers)
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
g++ -std=c++20 -O1 -I"$root/src" "$here/dmabuf_probe.cpp" "$root/src/WallpaperEngine/WebBrowser/IPC/DmabufChannel.cpp" -o "$here/dmabuf_probe" -lEGL -lGL
echo "$here/dmabuf_probe"

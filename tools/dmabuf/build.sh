#!/bin/bash
# builds tools/dmabuf/dmabuf_probe next to the script when it is missing or older than its sources (needs EGL and GL development headers)
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
channel=$root/src/WallpaperEngine/WebBrowser/IPC/DmabufChannel
for source in "$here/dmabuf_probe.cpp" "$channel.cpp" "$channel.h"; do
    if [ ! "$here/dmabuf_probe" -nt "$source" ]; then
        g++ -std=c++20 -O1 -I"$root/src" "$here/dmabuf_probe.cpp" "$channel.cpp" -o "$here/dmabuf_probe" -lEGL -lGL
        break
    fi
done
echo "$here/dmabuf_probe"

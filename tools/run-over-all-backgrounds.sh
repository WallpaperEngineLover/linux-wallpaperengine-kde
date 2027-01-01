#!/bin/bash
# Records every installed wallpaper with a build made with -DDEMOMODE=1 (it writes output.webm and stops) into output/: the
# video, a picture of it, the engine's log and the project.json
if [ $# -eq 0 ]; then
    echo "Please provide the current build's executable path. You might want to run this script off the same folder." >&2
    exit 1
fi

if [ -e output.webm ]; then
    echo "there is an output.webm in this folder already, move it away first" >&2
    exit 1
fi

mkdir -p output

for folder in ~/.steam/steam/steamapps/workshop/content/431960/*/; do
    [ -d "$folder" ] || continue
    bgid=$(basename "$folder")

    echo "Running wallpaperengine for background $bgid and waiting for it to finish"
    "$1" "$bgid" 2>&1 | grep -v "Error receiving video packet: " > "output/$bgid.log"

    if [ -f output.webm ]; then
        mv output.webm "output/$bgid.webm"
        ffmpeg -nostdin -y -ss 00:00:03 -i "output/$bgid.webm" -frames:v 1 "output/$bgid.jpg"
        cp "$folder/project.json" "output/$bgid.json"
    fi
done

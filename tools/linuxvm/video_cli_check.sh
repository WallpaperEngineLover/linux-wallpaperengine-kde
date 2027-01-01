#!/bin/bash
# video_cli_check.sh <vm|local> <video-optimize-cli.mjs> [we_manager app dir] - the headless video optimizer the wallpaper editor calls
# (we_manager's out/cli/video-optimize-cli.mjs, `npm run build:video-cli`) on a VM, without the we_manager window: generated videos in
# a scratch wallpaper folder go through describe, status, probe, plan, check and optimize the way the editor drives them (one JSON
# object per line on stdout, keep|discard on stdin, SIGTERM to cancel). Covers H.265 conversion, removing the sound, the fps cap, fit and
# fill scaling, one cut, several joined cuts (with and without sound), a stream-copy cut, a copy that only drops the sound,
# refusals (nothing to do, a cut outside the video, no sound to remove), discard, project.json following a webm to mkv, and a cancel
# that leaves the folder as it was. Needs ffmpeg and ffprobe in the guest (a cached copy is seeded like wem_ffmpeg_seed does), node
# in the guest or the we_manager app dir (its Electron runs the script as node). "local" runs everything on this machine in a
# scratch folder, to try the script itself. Prints one PASS|FAIL|SKIP line per check.
HERE=$(cd "$(dirname "$0")" && pwd)
vm=$1 cli=$2 app=${3:-}
[ -n "$vm" ] && [ -f "$cli" ] || { sed -n '2,10p' "$0"; exit 2; }
sshv() { if [ "$vm" = local ]; then bash -c "$1" </dev/null; else "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; fi; }
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }
skip() { echo "SKIP $1"; }
. "$HERE/wem_lib.sh"

W='$HOME/wecli-check'
sshv "rm -rf $W; mkdir -p $W/tool"
if [ "$vm" = local ]; then
    cp "$cli" "$(sshv "echo $W")/tool/cli.mjs"
else
    "$HERE/linuxvm.sh" scp "$vm" "$cli" wecli-check/tool/cli.mjs >/dev/null
fi
W=$(sshv "echo $W")

SEEDED='${XDG_DATA_HOME:-$HOME/.local/share}/we-manager/ffmpeg'
[ "$vm" != local ] && wem_ffmpeg_seed
FFMPEG=ffmpeg FFPROBE=ffprobe
if ! sshv 'command -v ffmpeg >/dev/null && command -v ffprobe >/dev/null'; then
    if ! sshv "test -x $SEEDED/ffmpeg && test -x $SEEDED/ffprobe"; then skip "no ffmpeg and ffprobe in the guest and no cached build to seed"; exit 0; fi
    FFMPEG=$(sshv "echo $SEEDED/ffmpeg") FFPROBE=$(sshv "echo $SEEDED/ffprobe")
fi
PATHFIX=
if ! sshv "$FFMPEG -hide_banner -encoders | grep -q libx264" && sshv "test -x $SEEDED/ffmpeg"; then
    FFMPEG=$(sshv "echo $SEEDED/ffmpeg") FFPROBE=$(sshv "echo $SEEDED/ffprobe")
fi
if sshv "$FFMPEG -hide_banner -encoders | grep -q libx264"; then H264=libx264 SRCCODEC=h264; else H264=mpeg4 SRCCODEC=mpeg4; fi

if sshv 'command -v node >/dev/null'; then
    NODE="${PATHFIX:-}node"
elif [ -n "$app" ] && [ "$vm" != local ]; then
    name=$(basename "$app")
    sshv "mkdir -p ~/wem"
    if ! sshv "test -x ~/wem/$name/we-manager"; then
        tar -C "$(dirname "$app")" -cf - "$name" | ssh -i "${LINUXVM:-$HOME/.local/share/linuxvm}/id_ed25519" -p "$(cat "${LINUXVM:-$HOME/.local/share/linuxvm}/vms/$vm/port")" \
            -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR lab@127.0.0.1 'mkdir -p ~/wem && tar -C ~/wem -xf -'
    fi
    NODE="${PATHFIX:-}ELECTRON_RUN_AS_NODE=1 \$HOME/wem/$name/we-manager --no-sandbox"
else
    skip "neither node nor a we_manager app dir to run the script with"; exit 0
fi

cli() { sshv "cd $W && ${NODE} tool/cli.mjs $*"; }
cli_keep() { sshv "cd $W && printf 'keep\n' | ${NODE} tool/cli.mjs $*"; }
cli_discard() { sshv "cd $W && printf 'discard\n' | ${NODE} tool/cli.mjs $*"; }
jfield() { python3 -I -c 'import json,sys
want=sys.argv[1]
for line in sys.stdin:
    try: o=json.loads(line)
    except ValueError: continue
    if o.get("event")==sys.argv[2]:
        v=o
        for k in want.split("."): v=v.get(k) if isinstance(v,dict) else None
        if v is not None: print(v)
        break' "$1" "$2"; }
vinfo() { sshv "$FFPROBE -v error -select_streams v:0 -show_entries stream=codec_name,width,height -of csv=p=0 $1"; }
ainfo() { sshv "$FFPROBE -v error -select_streams a -show_entries stream=codec_name -of csv=p=0 $1 | head -1"; }
rate() { sshv "$FFPROBE -v error -select_streams v:0 -show_entries stream=avg_frame_rate -of csv=p=0 $1"; }
dur() { sshv "$FFPROBE -v error -show_entries format=duration -of csv=p=0 $1"; }
near() { awk -v g="$1" -v w="$2" -v t="$3" 'BEGIN { d = g - w; if (d < 0) d = -d; exit !(d <= t) }'; }

# fresh <name> [sound|silent|webm] - a wallpaper folder with a 1280x720, 30 fps, 6 s h264 video
fresh() {
    local d=$W/$1 kind=${2:-sound} ext=mp4 v="-c:v $H264 -pix_fmt yuv420p -g 15" a='-c:a aac -shortest'
    [ "$kind" = webm ] && { ext=webm; v='-c:v libvpx -b:v 1M'; a='-c:a libvorbis -shortest'; }
    local src="-f lavfi -i testsrc2=size=1280x720:rate=30:duration=6"
    [ "$kind" != silent ] && src="$src -f lavfi -i sine=frequency=440:duration=6" || a=
    sshv "rm -rf $d; mkdir -p $d && cd $d && $FFMPEG -y -v error -nostdin $src $v $a vid.$ext &&
      echo '{\"title\":\"$1\",\"type\":\"video\",\"file\":\"vid.$ext\",\"preview\":\"preview.jpg\",\"tags\":[]}' > project.json"
}
leftovers() { sshv "ls -A $W/$1 | grep -c 'optimizing'"; }

fresh a sound || { fail "could not generate a test video (no h264 encoder in the guest's ffmpeg?)"; exit 1; }
SRC=$W/a/vid.mp4

out=$(cli describe)
[ "$(echo "$out" | jfield crf.min describe)" = 22 ] && [ "$(echo "$out" | jfield crf.max describe)" = 31 ] && pass "describe lists the CRF range 22-31" || fail "describe: $out"

out=$(cli status)
enc=$(echo "$out" | python3 -I -c 'import sys,json
for l in sys.stdin:
    try: o=json.loads(l)
    except ValueError: continue
    if o.get("event")=="status": print("+".join(e["encoder"] for e in o.get("encoders",[])))')
if [ -z "$enc" ]; then fail "no working H.265 encoder in the guest: $out"; exit 1; fi
pass "status finds H.265 encoders: $enc"

out=$(cli probe "$SRC")
[ "$(echo "$out" | jfield codec probe),$(echo "$out" | jfield width probe),$(echo "$out" | jfield hasAudio probe)" = $SRCCODEC,1280,True ] \
    && pass "probe reads codec, size and sound" || fail "probe: $out"

out=$(cli plan "$SRC" "'{}'")
[ -n "$(echo "$out" | jfield info.width plan)" ] && pass "plan answers for the video: $(echo "$out" | head -c 160)" || fail "plan: $out"

out=$(cli check "$SRC" "'{\"scale\":{\"width\":640,\"height\":360,\"mode\":\"fit\"}}'")
[ "$(echo "$out" | jfield resultSize.width check)" = 640 ] && pass "check predicts the scaled size" || fail "check scale: $out"
for bad in '{"cut":{"start":8,"end":9}}' '{"cut":{"start":0,"end":2,"more":[{"start":1,"end":3}]}}' '{"cut":{"start":0,"end":2,"copy":true,"more":[{"start":3,"end":4}]}}' '{"fps":60}' '{"scale":{"width":4000,"height":4000,"mode":"fit"}}'; do
    out=$(cli check "$SRC" "'$bad'"); rc=$?
    [ -n "$(echo "$out" | jfield message error)" ] && [ "$rc" != 0 ] && pass "check refuses $bad" || fail "check accepted $bad: $out"
done
out=$(cli check "$SRC" "'{\"encoder\":\"auto\"}'")
[[ $out == *'"ok":true'* ]] && pass "check accepts a plain conversion" || fail "check plain: $out"

run() { # <name> <options> -> the result line
    cli_keep optimize "$W/$1" "'$2'" "'{\"backupOriginal\":false}'"
}

out=$(run a '{"encoder":"auto"}')
[ -n "$(echo "$out" | jfield newSize result)" ] && pass "H.265 conversion ran ($(echo "$out" | jfield encoder result))" || fail "conversion: $out"
[ "$(vinfo $SRC)" = hevc,1280,720 ] && pass "the kept file is H.265 at the original size" || fail "kept file: $(vinfo $SRC)"
[ -n "$(ainfo $SRC)" ] && pass "the sound survived" || fail "the sound is gone"
[ "$(leftovers a)" = 0 ] && pass "no temp file left behind" || fail "temp file left in the folder"
out=$(run a '{"encoder":"auto"}'); rc=$?
[[ $out == *'"kind":"skip"'* ]] && pass "an H.265 file with nothing to change is refused" || fail "second conversion: $out"

fresh b sound
out=$(run b '{"encoder":"auto","removeAudio":true}')
[ -z "$(ainfo $W/b/vid.mp4)" ] && [ "$(vinfo $W/b/vid.mp4 | cut -d, -f1)" = hevc ] && pass "removeAudio gives H.265 without sound" || fail "removeAudio: $out"

fresh c silent
out=$(cli check "$W/c/vid.mp4" "'{\"removeAudio\":true}'")
[[ $out == *'"kind":"skip"'* ]] && pass "removeAudio on a video without sound is refused" || fail "silent removeAudio: $out"

fresh d sound
out=$(run d '{"encoder":"auto","removeAudio":true,"copyVideo":true}')
[ -z "$(ainfo $W/d/vid.mp4)" ] && [ "$(vinfo $W/d/vid.mp4)" = $SRCCODEC,1280,720 ] && pass "copyVideo + removeAudio only takes the sound off (video stays $SRCCODEC)" || fail "copy without sound: $out"

fresh e sound
out=$(run e '{"encoder":"auto","fps":15}')
near "$(rate $W/e/vid.mp4 | awk -F/ '{print $1/$2}')" 15 1 && pass "the fps cap gives 15 fps" || fail "fps cap: $(rate $W/e/vid.mp4) $out"

fresh f sound
out=$(run f '{"encoder":"auto","scale":{"width":640,"height":640,"mode":"fill"}}')
[ "$(vinfo $W/f/vid.mp4)" = hevc,640,640 ] && pass "fill scaling crops to 640x640" || fail "fill: $(vinfo $W/f/vid.mp4) $out"
fresh f2 sound
out=$(run f2 '{"encoder":"auto","scale":{"width":640,"height":640,"mode":"fit"}}')
[ "$(vinfo $W/f2/vid.mp4)" = hevc,640,360 ] && pass "fit scaling keeps the aspect (640x360)" || fail "fit: $(vinfo $W/f2/vid.mp4) $out"

fresh g sound
out=$(run g '{"encoder":"auto","cut":{"start":1,"end":4}}')
near "$(dur $W/g/vid.mp4)" 3 0.5 && pass "a re-encoded cut is about 3 s long ($(dur $W/g/vid.mp4))" || fail "cut: $(dur $W/g/vid.mp4) $out"
fresh h sound
out=$(run h '{"encoder":"auto","cut":{"start":0,"end":1,"more":[{"start":3,"end":5}]}}')
near "$(dur $W/h/vid.mp4)" 3 0.5 && [ -n "$(ainfo $W/h/vid.mp4)" ] && pass "joined cuts (1 s + 2 s) are about 3 s long and keep the sound" || fail "joined cut: $(dur $W/h/vid.mp4) $out"
fresh h2 silent
out=$(run h2 '{"encoder":"auto","cut":{"start":0,"end":1,"more":[{"start":3,"end":5}]}}')
near "$(dur $W/h2/vid.mp4)" 3 0.5 && [ -z "$(ainfo $W/h2/vid.mp4)" ] && pass "joined cuts of a silent video work" || fail "joined silent cut: $(dur $W/h2/vid.mp4) $out"
fresh h3 sound
out=$(run h3 '{"encoder":"auto","removeAudio":true,"cut":{"start":0,"end":1,"more":[{"start":3,"end":5}]}}')
[ -z "$(ainfo $W/h3/vid.mp4)" ] && near "$(dur $W/h3/vid.mp4)" 3 0.5 && pass "joined cuts without sound" || fail "joined cut, no sound: $out"
fresh i sound
out=$(run i '{"encoder":"auto","cut":{"start":0,"end":3,"copy":true}}')
[ "$(vinfo $W/i/vid.mp4 | cut -d, -f1)" = $SRCCODEC ] && near "$(dur $W/i/vid.mp4)" 3 1.2 && pass "a stream-copy cut keeps the codec and is about 3 s long" || fail "copy cut: $(dur $W/i/vid.mp4) $out"

fresh j sound
cp "$W/j/vid.mp4" "$W/j/before.mp4" 2>/dev/null || sshv "cp $W/j/vid.mp4 $W/j/before.mp4"
out=$(cli_discard optimize "$W/j" "'{\"encoder\":\"auto\",\"scale\":{\"width\":320,\"height\":180,\"mode\":\"fit\"}}'" "'{}'")
[[ $out == *'"kept":false'* ]] && [ "$(sshv "cmp $W/j/vid.mp4 $W/j/before.mp4 && echo same")" = same ] && [ "$(leftovers j)" = 0 ] \
    && pass "discard leaves the video as it was and removes the temp file" || fail "discard: $out"

fresh k webm
if sshv "test -s $W/k/vid.webm"; then
    out=$(run k '{"encoder":"auto"}')
    file=$(sshv "python3 -c \"import json;print(json.load(open('$W/k/project.json'))['file'])\"")
    [ "$(vinfo $W/k/$file | cut -d, -f1)" = hevc ] && [ "$file" = vid.mkv ] && pass "a webm becomes mkv and project.json follows ($file)" || fail "webm: file=$file $out"
else
    skip "the guest's ffmpeg has no VP8 encoder for the webm case"
fi

sshv "rm -rf $W/l; mkdir -p $W/l && cd $W/l && $FFMPEG -y -v error -nostdin -f lavfi -i testsrc2=size=1920x1080:rate=30:duration=40 -c:v $H264 -pix_fmt yuv420p vid.mp4 &&
  echo '{\"title\":\"l\",\"type\":\"video\",\"file\":\"vid.mp4\",\"preview\":\"preview.jpg\",\"tags\":[]}' > project.json"
alive() { sshv "s=\$(ps -o stat= -p \$(cat $W/l.pid) 2>/dev/null); [ -n \"\$s\" ] && [ \"\${s#Z}\" = \"\$s\" ]"; }
sshv "cd $W && rm -f l.log; ($NODE tool/cli.mjs optimize $W/l '{\"encoder\":\"libx265\",\"force\":true,\"crf\":22}' '{}' > l.log 2>&1 </dev/null & echo \$! > l.pid)"
started=
for _ in $(seq 90); do
    if sshv "grep -q '\"stage\":\"encoding\"' $W/l.log"; then started=1; break; fi
    alive || break
    sleep 1
done
if [ -z "$started" ]; then
    fail "the long job never reported encoding progress: $(sshv "tail -c 300 $W/l.log")"
else
    sshv "kill -TERM \$(cat $W/l.pid)"
    for _ in $(seq 30); do alive || break; sleep 1; done
    if alive; then
        sshv "kill -KILL \$(cat $W/l.pid)"; fail "the optimizer did not stop on SIGTERM"
    else
        [ "$(leftovers l)" = 0 ] && [ "$(vinfo $W/l/vid.mp4)" = $SRCCODEC,1920,1080 ] && pass "SIGTERM cancels, no temp file, the video is untouched" || fail "cancel left things behind: $(sshv "ls -A $W/l")"
        sleep 1
        [ -z "$(sshv "pgrep -f '[c]heck/l/'")" ] && pass "no ffmpeg process left after the cancel" || fail "ffmpeg still running after the cancel"
    fi
fi

sshv "rm -rf $W"
exit $status

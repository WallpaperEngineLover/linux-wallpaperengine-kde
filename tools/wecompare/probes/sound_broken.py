#!/usr/bin/env python3
"""Sound objects whose files are damaged or missing: isPlaying() of each at two times, one text line per case.

    sound_broken.py make <outdir>

WE drops a file it cannot open, but keeps it as an empty voice without a length when the audio device does not work. Render both sides
twice, with a private sink (wine/audio_sink.sh env, WE_PULSE_SERVER / HEADLESS_RENDER_PULSE_SERVER) and without one. "good loop" is
the control: it has to say true.
"""
import json
import math
import os
import random
import struct
import subprocess
import sys
import wave

CASES = [
    ('good loop', 'loop', ['good.wav']),
    ('good single', 'single', ['good.wav']),
    ('good random', 'random', ['good.wav']),
    ('broken loop', 'loop', ['broken.wav']),
    ('broken single', 'single', ['broken.wav']),
    ('broken random', 'random', ['broken.wav']),
    ('empty loop', 'loop', ['empty.wav']),
    ('missing loop', 'loop', ['missing.wav']),
    ('broken twice', 'loop', ['broken.wav', 'broken2.wav']),
    ('good and broken', 'loop', ['good.wav', 'broken.wav']),
]
WATCH = """'use strict';
let start = 0, early = '-';
export function update(v) {
  const s = thisScene.getLayer('sound%d');
  if (!s) return '%s: no layer';
  start += engine.frametime;
  if (early === '-' && start > 0.5) early = String(s.isPlaying());
  return '%s: ' + early + ' ' + (start > 5 ? s.isPlaying() : '-');
}"""


def make(out):
    os.makedirs(out + '/sounds', exist_ok=True)
    os.makedirs(out + '/fonts', exist_ok=True)
    assets = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
    subprocess.run(['cp', assets + '/fonts/RobotoMono-Regular.ttf', out + '/fonts/mono.ttf'], check=True)
    with wave.open(out + '/sounds/good.wav', 'wb') as f:
        f.setparams((1, 2, 44100, 0, 'NONE', ''))
        f.writeframes(b''.join(struct.pack('<h', int(3000 * math.sin(i * 0.06))) for i in range(88200)))
    noise = random.Random(3)
    for name in ('broken.wav', 'broken2.wav'):
        open(out + '/sounds/' + name, 'wb').write(bytes(noise.randrange(1, 200) for _ in range(4000)))
    open(out + '/sounds/empty.wav', 'wb').close()
    json.dump({"file": "scene.json", "type": "scene", "title": "sound broken", "general": {"properties": {}}},
              open(out + '/project.json', 'w'))
    objects = []
    for i, (name, mode, files) in enumerate(CASES):
        objects.append({"id": 10 + i, "name": "sound%d" % i, "origin": "0 0 0", "scale": "1 1 1", "angles": "0 0 0", "visible": True,
                        "sound": ["sounds/" + f for f in files], "playbackmode": mode, "volume": 0.5, "mintime": 1.0, "maxtime": 1.0})
    for i, (name, _, _) in enumerate(CASES):
        objects.append({"id": 50 + i, "name": "line%d" % i, "origin": "10 %d 0" % (1040 - i * 50), "scale": "1 1 1",
                        "angles": "0 0 0", "visible": True, "text": {"script": WATCH % (i, name, name), "value": "-"},
                        "font": "fonts/mono.ttf", "pointsize": 8, "color": "1 1 1", "alpha": 1.0, "horizontalalign": "left",
                        "verticalalign": "center", "padding": 0, "size": "1500 44"})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False}, "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        sys.exit(__doc__)

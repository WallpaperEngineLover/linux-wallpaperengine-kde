#!/usr/bin/env python3
"""The band range of an audio response block (`audioprocessingfrequencystart` / `audioprocessingfrequencyend`), in live WE and in
this engine (`Render/Objects/AudioBandRange.h`, wallpaper64 `sub_1401C1E20` / `sub_14022A8A0`).

    audio_band_range.py make <outdir>          writes the scene
    audio_band_range.py read <png> [--we]      prints the lit pixel count of each tile (0 = no particles)
    audio_band_range.py tone <seconds> [hz]    plays one low sine into the private sink of wine/audio_sink.sh (start it first)

Six particle systems whose box emitter has an audio response (mode 3, bounds 0.3 .. 0.6, rate 60 times the response) and a different
band range each. A low tone only excites the lowest bands, so a system emits when its range includes them:
  tile 0  0 .. 1        emits (the default range, control)
  tile 1  14 .. 15      does not (control)
  tile 2  15 .. 0       emits: end below start swaps them, 0 .. 15
  tile 3  -1 .. 0       emits: a negative start is 15 as unsigned, then swapped: 0 .. 15
  tile 4  14 .. -1      does not: -1 is 15, so 14 .. 15 (a signed reading would swap to -1 .. 14 and emit)
  tile 5  40 .. 40      does not: both are 15 (a range that kept 40 would read past the buffer)
Live WE: `WE_PULSE_SERVER` / `WE_PULSE_COOKIE` from `audio_sink.sh env` on `render_we.py <outdir>` while the tone plays; ours: headless_render.sh
with the same `PULSE_SERVER` / `PULSE_COOKIE` (not render_ours.sh, it sets a dead server). A silent sink makes WE under Wine draw junk bars.
"""
import json
import math
import os
import subprocess
import sys

import numpy as np
from PIL import Image

CASES = [(0, 1), (14, 15), (15, 0), (-1, 0), (14, -1), (40, 40)]
EXPECT = [True, False, True, True, False, False]
COLS = 3


def centre(i):
    return 400 + (i % COLS) * 560, 780 - (i // COLS) * 460


def make(out):
    for d in ('particles', 'materials/particle', 'models'):
        os.makedirs('%s/%s' % (out, d), exist_ok=True)
    json.dump({"file": "scene.json", "type": "scene", "title": "audio band range", "general": {"properties": {}, "supportsaudioprocessing": True}}, open(out + '/project.json', 'w'))
    json.dump({"passes": [{"blending": "additive", "cullmode": "nocull", "depthtest": "disabled", "depthwrite": "disabled",
                           "shader": "genericparticle", "textures": ["particle/halo"]}]}, open(out + '/materials/particle/m.json', 'w'))
    objects = []
    for i, (start, end) in enumerate(CASES):
        json.dump({"emitter": [{"name": "boxrandom", "id": 1, "rate": 60, "distancemax": "120 120 0", "distancemin": "-120 -120 0",
                                "origin": "0 0 0", "audioprocessingmode": 3, "audioprocessingbounds": "0.3 0.6",
                                "audioprocessingexponent": 1.0, "audioprocessingfrequencystart": start,
                                "audioprocessingfrequencyend": end}],
                   "initializer": [{"name": "lifetimerandom", "min": 1, "max": 1}, {"name": "sizerandom", "min": 40, "max": 40}],
                   "operator": [], "renderer": [{"name": "sprite"}], "material": "materials/particle/m.json", "maxcount": 300},
                  open(out + '/particles/p%d.json' % i, 'w'))
        x, y = centre(i)
        objects.append({"id": 10 + i, "name": "p%d" % i, "particle": "particles/p%d.json" % i, "origin": "%d %d 0" % (x, y),
                        "scale": "1 1 1", "angles": "0 0 0", "visible": True})
    json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
               "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": "0 0 0", "bloom": False,
                           "cameraparallax": False},
               "objects": objects}, open(out + '/scene.json', 'w'), indent=1)


def read(path, we):
    image = Image.open(path).convert('RGB')
    if we:
        image = image.crop((4, 30, image.width, image.height))
    pixels = np.asarray(image).astype(np.float32)
    height, width = pixels.shape[:2]
    kx, ky = width / 1920.0, height / 1080.0
    for i, (start, end) in enumerate(CASES):
        cx, cy = centre(i)
        x0, x1 = int((cx - 220) * kx), int((cx + 220) * kx)
        y0, y1 = int((1080 - cy - 220) * ky), int((1080 - cy + 220) * ky)
        lit = int((pixels[y0:y1, x0:x1].max(2) > 40).sum())
        print('tile %d  %3d .. %3d   lit pixels %6d   expected %s' % (i, start, end, lit, 'emits' if EXPECT[i] else 'silent'))


def private_sink_only():
    """Never play into the desktop's audio server: PULSE_SERVER has to name the private sink of wine/audio_sink.sh."""
    server = os.environ.get('PULSE_SERVER', '')
    if 'pulse-null' not in server:
        sys.exit('refusing to play: PULSE_SERVER is "%s", not the private sink (eval "$(wine/audio_sink.sh env)" in the same shell)' % server)


def tone(seconds, hz=100.0):
    private_sink_only()
    rate = 48000
    t = np.arange(int(rate * seconds)) / rate
    signal = np.sin(2 * math.pi * hz * t) * 0.3
    data = np.stack([signal, signal], axis=1).astype('<f4').tobytes()
    subprocess.Popen(['pacat', '--playback', '--format=float32le', '--rate=48000', '--channels=2', '--latency-msec=20'],
                     stdin=subprocess.PIPE).communicate(data)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        read(sys.argv[2], '--we' in sys.argv)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'tone':
        tone(float(sys.argv[2]), float(sys.argv[3]) if len(sys.argv) > 3 else 100.0)
    else:
        print(__doc__)

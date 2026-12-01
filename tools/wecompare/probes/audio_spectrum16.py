#!/usr/bin/env python3
"""The 16 band spectrum a shader gets (`g_AudioSpectrum16Left`, the AUDIOPROCESSING combo), read back from the picture.

    audio_spectrum16.py make <outdir> [channel]      scene <outdir>/spectrum16: 16 white tiles on black, tile k pulses its
                                                     alpha with band k (pulse effect, AUDIOPROCESSING channel 1 left,
                                                     2 right, 3 both; bounds 0..1, exponent 1, amount 1)
    audio_spectrum16.py tone <seconds> <level> [low high count]   a comb of sines (default 57, 40 Hz to 16 kHz, log spaced,
                                                     each at <level>) played into the private sink of
                                                     wine/audio_sink.sh (start it first; `eval "$(wine/audio_sink.sh env)"`)
    audio_spectrum16.py read <png> [<png> ...]       the 16 tile values (0..1) of each picture

Live WE: `WE_PULSE_SERVER` / `WE_PULSE_COOKIE` from `audio_sink.sh env` on `render_we.py <outdir>/spectrum16` while a tone
plays; ours: headless_render.sh with the same `PULSE_SERVER` / `PULSE_COOKIE` (not render_ours.sh, it sets a dead server).
A silent sink is not "zero": WE under Wine draws junk bars from a suspended sink, always play a signal.
"""
import json
import math
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
TOOL = os.environ.get('LWE_EDITOR_TOOL', os.path.join(SRC, 'build', 'output', 'lwe-editor-tool'))
COLS, ROWS, SIZE = 4, 4, 160
W, H = 1920, 1080


def tile_centre(k):
    col, row = k % COLS, k // COLS
    x = W / 2 + (col - (COLS - 1) / 2) * SIZE * 1.6
    y = H / 2 + ((ROWS - 1) / 2 - row) * SIZE * 1.6
    return x, y


def make(out, channel):
    scene = os.path.join(out, 'spectrum16')
    shutil.rmtree(scene, ignore_errors=True)
    subprocess.run([TOOL, 'new', scene, 'spectrum16', str(W), str(H)], check=True, stdout=subprocess.DEVNULL)
    for k in range(16):
        x, y = tile_centre(k)
        subprocess.run([TOOL, 'add-solid', scene, 'band%d' % k, str(SIZE), str(SIZE), str(x), str(y), '1 1 1'], check=True,
                       stdout=subprocess.DEVNULL)
    path = os.path.join(scene, 'scene.json')
    doc = json.load(open(path, encoding='utf-8-sig'))
    ids = [o['id'] for o in doc['objects']]
    for object_id in ids:
        subprocess.run([TOOL, 'add-effect', scene, str(object_id), 'pulse', ASSETS], check=True, stdout=subprocess.DEVNULL)
    doc = json.load(open(path, encoding='utf-8-sig'))
    doc['general']['clearcolor'] = '0.00000 0.00000 0.00000'
    doc['general']['bloom'] = False
    for k, obj in enumerate(doc['objects']):
        pass_ = obj['effects'][0]['passes'][0]
        pass_['combos'] = {'AUDIOPROCESSING': channel, 'PULSEALPHA': 1, 'PULSECOLOR': 0}
        pass_['constantshadervalues'] = {'frequencymin': k, 'frequencymax': k, 'audiobounds': '0 1', 'audioexponent': 1,
                                         'audioamount': 1}
    json.dump(doc, open(path, 'w', encoding='utf-8'), indent='\t')
    # WE (sub_14010D100) and this engine capture only for a project whose general has supportsaudioprocessing; the
    # audioprocessing user property is the switch the original editor adds next to it
    project_path = os.path.join(scene, 'project.json')
    project = json.load(open(project_path, encoding='utf-8-sig'))
    general = project.setdefault('general', {})
    general['supportsaudioprocessing'] = True
    general.setdefault('properties', {})['audioprocessing'] = {'order': 0, 'text': 'ui_editor_properties_audio_processing',
                                                              'type': 'bool', 'value': True}
    json.dump(project, open(project_path, 'w', encoding='utf-8'), indent='\t')
    print(scene)


def private_sink_only():
    """Never play into the desktop's audio server: PULSE_SERVER has to name the private sink of wine/audio_sink.sh."""
    server = os.environ.get('PULSE_SERVER', '')
    if 'pulse-null' not in server:
        sys.exit('refusing to play: PULSE_SERVER is "%s", not the private sink (eval "$(wine/audio_sink.sh env)" in the same shell)' % server)


def tone(seconds, level, low=40.0, high=16000.0, count=57):
    private_sink_only()
    rate = 48000
    t = np.arange(int(rate * seconds)) / rate
    freqs = [low * (high / low) ** (i / (count - 1)) for i in range(count)]
    rng = np.random.default_rng(1)
    signal = sum(np.sin(2 * math.pi * f * t + rng.uniform(0, 2 * math.pi)) for f in freqs) * level
    data = np.clip(np.stack([signal, signal], axis=1), -1, 1).astype('<f4').tobytes()
    player = subprocess.Popen(['pacat', '--playback', '--format=float32le', '--rate=48000', '--channels=2', '--latency-msec=20'],
                              stdin=subprocess.PIPE)
    player.communicate(data)


def read(png):
    a = np.asarray(Image.open(png).convert('L'), np.float32) / 255.0
    h, w = a.shape
    values = []
    for k in range(16):
        x, y = tile_centre(k)
        cx, cy = int(x / W * w), int((1 - y / H) * h)
        r = max(2, int(SIZE / W * w * 0.3))
        values.append(float(a[cy - r:cy + r, cx - r:cx + r].mean()))
    return values


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    elif len(sys.argv) >= 4 and sys.argv[1] == 'tone':
        extra = [float(x) for x in sys.argv[4:6]] + ([int(sys.argv[6])] if len(sys.argv) > 6 else [])
        tone(float(sys.argv[2]), float(sys.argv[3]), *extra)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'read':
        for png in sys.argv[2:]:
            print(os.path.basename(png), ' '.join('%.3f' % v for v in read(png)))
    else:
        print(__doc__)

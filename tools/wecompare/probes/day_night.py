#!/usr/bin/env python3
"""WE 2.9 day / night playlists: which list live WE and this engine show for fixed times, a place or neither. A playlist
holds an orange day scene and a blue night scene (tagged "night"), the cases are built around the current minute.

    day_night.py we <workdir> [case...]      live WE, the rig's config.json is put back afterwards
    day_night.py ours <workdir> [case...]    this engine, with a private HOME whose Steam tree holds the config

Prints `<case> day|night|?` per case; `switch` starts by day, its sunset is the next full minute, and is sampled twice.
Environment like render_we.py (WE_WINE_DIR, WE_PREFIX, WE_INSTALL=we29). `place` cases set general.user.geolocation.
"""
import json
import os
import shutil
import signal
import subprocess
import sys
import time

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.abspath(HERE + '/../../..')
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')


def cases():
    now = time.localtime()
    minute = now.tm_hour * 60 + now.tm_min
    at = lambda offset: (minute + offset) % 1440
    utc = time.gmtime()
    noon = -((utc.tm_hour + utc.tm_min / 60) - 12) * 15
    midnight = (noon + 360) % 360 - 180
    return {
        'times-day': ({"daynightsource": "timer", "sunrise": at(-60), "sunset": at(60)}, None),
        'times-night': ({"daynightsource": "timer", "sunrise": at(60), "sunset": at(-60)}, None),
        'times-before': ({"daynightsource": "timer", "sunrise": at(30), "sunset": at(90)}, None),
        'times-edge-rise': ({"daynightsource": "timer", "sunrise": at(0), "sunset": at(90)}, None),
        'times-equal': ({"daynightsource": "timer", "sunrise": at(0), "sunset": at(0)}, None),
        'times-over': ({"daynightsource": "timer", "sunrise": at(-60) + 1440 * 3, "sunset": at(60) - 1440}, None),
        'place-noon': ({"daynightsource": "location", "sunrise": at(60), "sunset": at(-60)}, (0.0, noon)),
        'place-midnight': ({"daynightsource": "location", "sunrise": at(-60), "sunset": at(60)}, (0.0, midnight)),
        'place-north': ({"daynightsource": "location"}, (85.0, 0.0)),
        'place-south': ({"daynightsource": "location"}, (-85.0, 0.0)),
        'place-none': ({"daynightsource": "location", "sunrise": at(60), "sunset": at(-60)}, None),
        'switch': ({"daynightsource": "timer", "sunrise": at(-60), "sunset": at(1)}, None),
    }


def scenes(work):
    for name, color in (('day', '1 0.5 0'), ('night', '0 0.2 1')):
        folder = os.path.join(work, name)
        os.makedirs(folder, exist_ok=True)
        json.dump({"file": "scene.json", "type": "scene", "title": name, "general": {"properties": {}}},
                  open(folder + '/project.json', 'w'))
        json.dump({"version": 3, "camera": {"center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0"},
                   "general": {"orthogonalprojection": {"width": 1920, "height": 1080}, "clearcolor": color, "bloom": False,
                               "camerafade": False, "cameraparallax": False},
                   "objects": [{"id": 1, "name": "s", "image": "models/util/solidlayer.json", "size": "1920 1080",
                                "origin": "960 540 0", "color": color, "visible": True}]}, open(folder + '/scene.json', 'w'))


def playlist(work, name, settings, prefix=''):
    full = {"mode": "daynight", "daynighttiming": "never", "delay": 60, "order": "sequential", "transition": "none",
            "transitiontime": 0, "updateonpause": False, "videosequence": False}
    full.update(settings)
    return {"name": name, "settings": full, "items": [
        {"file": prefix + os.path.join(work, 'day/scene.json')}, {"file": prefix + os.path.join(work, 'night/scene.json'), "tag": "night"}]}


def verdict(image):
    r, _, b = np.asarray(image.convert('RGB')).reshape(-1, 3).mean(0)
    return 'day' if r > 150 and b < 90 else 'night' if b > 150 and r < 90 else '? (%d %d)' % (r, b)


def run_we(work, wanted):
    sys.argv = ['render_we.py']
    sys.path.insert(0, HERE + '/..')
    import mss
    import render_we as rig
    install = rig.S + '/' + os.environ.get('WE_INSTALL', 'we29')
    path = install + '/config.json'
    backup = path + '.day_night'
    # a run that was killed left the original there
    if os.path.exists(backup):
        shutil.move(backup, path)
    shutil.copy2(path, backup)
    signal.signal(signal.SIGTERM, lambda number, frame: sys.exit(128 + number))
    subprocess.run(['bash', rig.HERE + '/we_display.sh'], stdout=subprocess.DEVNULL, check=True)
    try:
        with mss.MSS(display=rig.D) as screen:
            for name in wanted:
                settings, place = cases()[name]
                config = json.load(open(backup))
                for user, value in config.items():
                    if isinstance(value, dict) and 'general' in value:
                        value['general']['playlists'] = [playlist(work, 'dn', settings, 'Z:')]
                        value['general']['user'].pop('geolocation', None)
                        if place:
                            value['general']['user']['geolocation'] = {"latitude": place[0], "longitude": place[1],
                                                                       "timestamp": int(time.time())}
                json.dump(config, open(path, 'w'))
                subprocess.run([rig.WINESERVER, '-k'], env=rig.env, stderr=subprocess.DEVNULL)
                time.sleep(1)
                # a playlist opens on the desktop only, wedesktop.exe (built by wine/we_full.sh, WE_DESKTOP=1) stands in for it
                subprocess.Popen([rig.WINE, rig.S + '/wedesktop.exe'], env=rig.env, stdout=subprocess.DEVNULL,
                                 stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL, start_new_session=True)
                time.sleep(3)
                process = subprocess.Popen([rig.WINE, 'wallpaper64.exe', '-control', 'openPlaylist', '-playlist', 'dn', '-monitor', '0',
                                            '-silent'], cwd=install, env=rig.env, stdout=subprocess.DEVNULL,
                                           stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL, start_new_session=True)
                seen = '?'
                start = time.time()
                while time.time() - start < 14 and seen.startswith('?'):
                    rig.hide_ui()
                    time.sleep(0.4)
                    seen = verdict(rig.grab(screen).crop((200, 800, 1700, 1000)))
                if name == 'switch':
                    time.sleep(62 - time.localtime().tm_sec + 3)
                    rig.hide_ui()
                    seen += ' -> ' + verdict(rig.grab(screen).crop((200, 800, 1700, 1000)))
                print('%-16s %s' % (name, seen), flush=True)
                process.poll()
    finally:
        subprocess.run([rig.WINESERVER, '-k'], env=rig.env, stderr=subprocess.DEVNULL)
        shutil.move(backup, path)


def run_ours(work, wanted):
    home = os.path.join(work, 'home')
    app = home + '/.local/share/Steam/steamapps/common/wallpaper_engine'
    os.makedirs(app, exist_ok=True)
    os.makedirs(home + '/.local/share/Steam/steamapps/workshop/content/431960', exist_ok=True)
    if not os.path.lexists(app + '/assets'):
        os.symlink(ASSETS, app + '/assets')
    output = os.environ.get('LWE', SRC + '/build/output')
    binary = output + '/lwe-regress-bin'
    shutil.copy(output + '/linux-wallpaperengine', binary)
    for name in wanted:
        settings, place = cases()[name]
        general = {"playlists": [playlist(work, 'dn', settings)], "user": {}}
        if place:
            general['user']['geolocation'] = {"latitude": place[0], "longitude": place[1], "timestamp": int(time.time())}
        json.dump({"steamuser": {"general": general}}, open(app + '/config.json', 'w'))
        seen = []
        for delay in ([20, 30 * (62 - time.localtime().tm_sec + 3)] if name == 'switch' else [20]):
            shot = os.path.join(work, 'ours_%s.png' % name)
            env = dict(os.environ, HOME=home, HEADLESS_RENDER_SIZE='640x360', HEADLESS_RENDER_DELAY=str(delay), HEADLESS_RENDER_TIMEOUT='90',
                       LD_LIBRARY_PATH=output, PULSE_SERVER='unix:/nonexistent-pulse', PIPEWIRE_REMOTE='/nonexistent-pipewire')
            with open(os.path.join(work, 'ours_%s.log' % name), 'w') as log:
                subprocess.run([SRC + '/tools/headless_render.sh', binary, shot, '--assets-dir', ASSETS, '--fps', '30', '--silent',
                                '--playlist', 'dn'], env=env, stdout=log, stderr=log, stdin=subprocess.DEVNULL)
            picture = verdict(Image.open(shot)) if os.path.exists(shot) else 'no picture'
            switched = 'switches to its night list' in open(os.path.join(work, 'ours_%s.log' % name)).read()
            seen.append('night (log)' if switched else picture)
        print('%-16s %s' % (name, ' -> '.join(seen)), flush=True)


if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] not in ('we', 'ours'):
        sys.exit(__doc__)
    mode, folder, names = sys.argv[1], os.path.abspath(sys.argv[2]), sys.argv[3:] or list(cases())
    os.makedirs(folder, exist_ok=True)
    scenes(folder)
    (run_we if mode == 'we' else run_ours)(folder, names)

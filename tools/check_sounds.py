#!/usr/bin/env python3
"""Checks when wallpapers are heard, with small ones made here:
  a sound that plays once is heard after a normal switch and after prepare= too,
  a scene on a screen that --audio-screen silences is not heard while it loads,
  a video and a scene started before the sound server is there get their sound once the server is, again after a restart,
  and a server that hangs does not stop the scene's picture.
The scenes play into SDL's disk driver, the video into a private server (tools/wecompare/wine/audio_sink.sh), nothing
reaches the desktop's. Needs ffmpeg and numpy, takes about a minute.

Usage: tools/check_sounds.py [--binary B] [--assets A]
"""
import argparse
import json
import os
import resource
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
RATE = 48000 * 2


def ffmpeg(*arguments):
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', *arguments], check=True)


def make_scene(folder, mode):
    (folder / 'sounds').mkdir(parents=True)
    ffmpeg('-f', 'lavfi', '-i', 'sine=frequency=440:duration=3', str(folder / 'sounds/tone.mp3'))
    objects = [{'id': 1, 'name': 'tone', 'sound': ['sounds/tone.mp3'], 'playbackmode': mode, 'volume': 1.0,
                'startsilent': False, 'origin': '0 0 0', 'angles': '0 0 0', 'scale': '1 1 1'}]
    # what comes after the sound keeps the scene loading while it already plays
    objects += [{'id': 10 + i, 'name': f't{i}', 'text': {'value': f'text {i}'}, 'font': 'systemfont_arial',
                 'pointsize': 20 + i, 'origin': '640 360 0', 'angles': '0 0 0', 'scale': '1 1 1', 'size': '400 100'}
                for i in range(40)]
    (folder / 'scene.json').write_text(json.dumps({
        'camera': {'center': '0 0 0', 'eye': '0 0 1', 'up': '0 1 0'},
        'general': {'orthogonalprojection': {'width': 1280, 'height': 720}, 'clearcolor': '0 0 0'},
        'objects': objects, 'version': 1}))
    (folder / 'project.json').write_text(json.dumps({'file': 'scene.json', 'type': 'scene', 'title': mode}))
    return folder


def make_video(folder, sound):
    folder.mkdir()
    tone = ['-f', 'lavfi', '-i', 'sine=frequency=440:duration=4', '-c:a', 'aac'] if sound else []
    ffmpeg('-f', 'lavfi', '-i', 'color=c=red:s=320x180:r=30:d=4', *tone, '-pix_fmt', 'yuv420p', str(folder / 'video.mp4'))
    (folder / 'project.json').write_text(json.dumps({'file': 'video.mp4', 'type': 'video', 'title': folder.name}))
    return folder


class Engine:
    def __init__(self, args, work, wallpaper, environment, *extra):
        runtime = work / 'engine-run'
        runtime.mkdir(mode=0o700, exist_ok=True)
        self.control = work / 'control'
        self.log = work / 'log'
        env = {'PATH': os.environ['PATH'], 'HOME': os.environ['HOME'], 'LANG': 'C.UTF-8', 'XDG_RUNTIME_DIR': str(runtime),
               'XDG_SESSION_TYPE': 'headless', 'PULSE_SERVER': 'unix:/nonexistent', 'PIPEWIRE_REMOTE': '/nonexistent',
               'DBUS_SESSION_BUS_ADDRESS': 'unix:path=/nonexistent', 'DBUS_SYSTEM_BUS_ADDRESS': 'unix:path=/nonexistent',
               **environment}
        with open(self.log, 'wb') as log:
            self.process = subprocess.Popen(
                [args.binary, '--assets-dir', args.assets, '--window', '0x0x640x360', '--fps', '30', '--no-audio-processing',
                 '--control-file', str(self.control), *extra, str(wallpaper)], env=env, stdout=log, stderr=subprocess.STDOUT)

    def request(self, line):
        partial = Path(f'{self.control}.new')
        partial.write_text(line + '\n')
        partial.rename(self.control)
        self.process.send_signal(signal.SIGUSR1)

    def stop(self):
        self.process.terminate()
        try:
            self.process.wait(15)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()


def heard(args, work, start, requests, *extra):
    """seconds of sound the engine played"""
    raw = work / 'sound.raw'
    raw.unlink(missing_ok=True)
    engine = Engine(args, work, start, {'SDL_AUDIODRIVER': 'disk', 'SDL_DISKAUDIOFILE': str(raw)}, *extra)
    try:
        for line in requests:
            time.sleep(3)
            engine.request(line)
        time.sleep(5)
        if engine.process.poll() is not None:
            sys.exit(f'FAIL the engine ended early:\n{engine.log.read_text(errors="replace")[-800:]}')
    finally:
        engine.stop()
    log = engine.log.read_text(errors='replace')
    if 'Hotswapping wallpaper to' not in log or 'Hotswap failed' in log:
        sys.exit(f'FAIL the scene never came on:\n{log[-800:]}')
    samples = np.abs(np.fromfile(raw, dtype=np.float32))
    blocks = samples[:len(samples) // 960 * 960].reshape(-1, 960)
    return float((blocks.max(axis=1) > 1e-4).sum() * 960 / RATE)


def sink(work, command):
    subprocess.run([str(ROOT / 'tools/wecompare/wine/audio_sink.sh'), command], env={**os.environ, 'WE_LIVE_DIR': str(work)},
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60, check=False)


def plays_within(environment, seconds, stream='video.mp4'):
    """whether a stream of the wallpaper turns up at the server"""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        listed = subprocess.run(['pactl', 'list', 'sink-inputs'], env={**os.environ, **environment}, capture_output=True,
                                text=True, timeout=10, check=False).stdout
        if stream in listed:
            return True
        time.sleep(1)
    return False


def loudness(work):
    """the loudest sample the server plays within two seconds"""
    wav = work / 'server.wav'
    wav.unlink(missing_ok=True)
    subprocess.run([str(ROOT / 'tools/wecompare/wine/audio_sink.sh'), 'record', str(wav), '2'],
                   env={**os.environ, 'WE_LIVE_DIR': str(work)}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   timeout=30, check=False)
    # float samples after the header of the data chunk
    samples = wav.read_bytes().partition(b'data')[2][4:] if wav.exists() else b''
    samples = np.frombuffer(samples[:len(samples) // 4 * 4], dtype=np.float32)
    return float(np.nanmax(np.abs(samples), initial=0.0))


def signal_server(work, number):
    """the sound servers of this check only, by their runtime folder"""
    for entry in Path('/proc').iterdir():
        try:
            if (entry / 'comm').read_text().strip() in ('pipewire-pulse', 'pulseaudio') \
                    and f'XDG_RUNTIME_DIR={work}/run/pulse-null'.encode() in (entry / 'environ').read_bytes().split(b'\0'):
                os.kill(int(entry.name), number)
        except (OSError, ValueError):
            continue


def longest_pause(picture, seconds):
    """the longest time without a new picture"""
    end, last, changed, longest = time.monotonic() + seconds, None, time.monotonic(), 0.0
    while time.monotonic() < end:
        stamp = picture.stat().st_mtime_ns if picture.exists() else None
        if stamp != last:
            last, changed = stamp, time.monotonic()
        longest = max(longest, time.monotonic() - changed)
        time.sleep(0.05)
    return longest


def check_scene(args, work, scene, server, report):
    picture = work / 'frame.bmp'
    engine = Engine(args, work, scene, {**server, 'SDL_AUDIODRIVER': 'pulseaudio'}, '--screenshot', str(picture),
                    '--screenshot-delay', '3', '--screenshot-repeat')
    try:
        time.sleep(3)
        sink(work, 'start')
        there = plays_within(server, 20, 'linux-wallpaper')
        loud = loudness(work)
        report('scene started before the sound server', there and loud > 0.003, f'stream {there}, loudness {loud:.3f}')
        signal_server(work, signal.SIGSTOP)
        pause = longest_pause(picture, 12)
        report('picture of the scene while the sound server hangs', pause < 1.5, f'longest pause {pause:.2f} s')
        signal_server(work, signal.SIGCONT)
        sink(work, 'stop')
        pause = longest_pause(picture, 8)
        report('picture of the scene without the sound server', pause < 1.5, f'longest pause {pause:.2f} s')
        sink(work, 'start')
        there = plays_within(server, 40, 'linux-wallpaper')
        loud = loudness(work)
        report('scene after a restart of the sound server', there and loud > 0.003, f'stream {there}, loudness {loud:.3f}')
        signal_server(work, signal.SIGSTOP)
        began = time.monotonic()
        engine.stop()
        took = time.monotonic() - began
        report('end while the sound server hangs', took < 8 and engine.process.returncode == 0,
               f'{took:.1f} s, exit status {engine.process.returncode}')
    finally:
        signal_server(work, signal.SIGCONT)
        engine.stop()
        sink(work, 'stop')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--binary', default=str(ROOT / 'build/output/linux-wallpaperengine'))
    parser.add_argument('--scene-only', action='store_true', help='only the scene and its sound server')
    parser.add_argument('--assets', default=os.environ.get(
        'LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets'))
    args = parser.parse_args()
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    failed = False

    def report(what, ok, detail):
        nonlocal failed
        failed = failed or not ok
        print(f'{"PASS" if ok else "FAIL"} {what}: {detail}', flush=True)

    with tempfile.TemporaryDirectory(prefix='lwe-sounds-') as name:
        work = Path(name)
        silent = make_video(work / 'silent', False)
        once = make_scene(work / 'once', 'single')
        loop = make_scene(work / 'loop', 'loop')

        server = {'PULSE_SERVER': f'unix:{work}/run/pulse-null/native', 'PULSE_COOKIE': f'{work}/run/pulse-null/cookie',
                  'PULSE_LATENCY_MSEC': '20', 'ALSA_CONFIG_PATH': '/dev/null'}

        if args.scene_only:
            check_scene(args, work, loop, server, report)
            sys.exit(1 if failed else 0)

        seconds = heard(args, work, silent, [f'path={once}'])
        report('one time sound', seconds > 2, f'heard for {seconds:.1f} s of 3 s')
        seconds = heard(args, work, silent, [f'prepare={once}', f'path={once}'])
        report('one time sound of a prepared scene', seconds > 2, f'heard for {seconds:.1f} s of 3 s')
        seconds = heard(args, work, silent, [f'path={loop}'], '--audio-screen', 'another')
        report('scene on a silent screen', seconds == 0, f'heard for {seconds:.2f} s')

        engine = Engine(args, work, make_video(work / 'sound', True), server)
        try:
            time.sleep(3)
            sink(work, 'start')
            there = plays_within(server, 20)
            report('video started before the sound server', there, 'plays' if there else 'stays silent')
            sink(work, 'stop')
            time.sleep(4)
            sink(work, 'start')
            there = plays_within(server, 20)
            report('video after a restart of the sound server', there, 'plays' if there else 'stays silent')
        finally:
            engine.stop()
            sink(work, 'stop')

        check_scene(args, work, loop, server, report)

    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()

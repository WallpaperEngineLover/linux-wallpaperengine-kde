#!/usr/bin/env python3
"""Real Wallpaper Engine reference frames under Wine, a fresh WE instance per item.

    render_we.py [ids...]      (default: every item in the scan.py database)
    render_we.py <dir|scene.json|scene.pkg> ...   test scenes, frames go to $REFS/<dir name>

Writes $REFS/<id>/f*.png (default ~/.local/share/we_live/refs; full :98 screen, window at +4+30) + we.log.
Items that already have frames are skipped unless FORCE=1. Instead of fixed sleeps it waits until the window
isn't a flat colour any more (the first rendered frame), then SETTLE seconds, then FRAMES frames INTERVAL
seconds apart (env overrides). -control openWallpaper sent to a running instance doesn't switch wallpapers under
Wine (it only brings the UI window back), hence one instance per item.
Audio is pointed at dead sockets, see README.md. Setup of the Wine prefix: README.md.
WE_EXTRA_ARGS adds command line arguments to WE (`-preset <name>` opens the wallpaper with one of config.json's saved presets).
WE_PROTON=<name> runs an installed Proton build (wine/proton.sh) with frames in $WE_LIVE_DIR/refs_proton/<name>,
WE_WINE_DIR/WE_PREFIX another Wine build like the wine/ scripts. WE_INSTALL=we29 runs the 2.9 copy ($WE_LIVE_DIR/we29:
wallpaper64.exe and version.json from the install's distribution/, the rest linked) instead of we28.
"""
import json, os, shutil, subprocess, sys, time
import resource
import numpy as np
import mss
from PIL import Image
from Xlib import display as xdisplay

S = os.environ.get('WE_LIVE_DIR', os.path.expanduser('~/.local/share/we_live'))
HERE = os.path.dirname(os.path.abspath(__file__)) + '/wine'
W = os.environ.get('LWE_WORKSHOP_DIR', '/workspace/SteamLibrary/steamapps/workshop/content/431960')
LIB = os.environ.get('LWE_LIBRARY_DIR', os.path.expanduser('~/.local/share/lwe-library'))
PROTON = os.environ.get('WE_PROTON')
if PROTON:
    out = subprocess.run(['bash', HERE + '/proton.sh', 'env', PROTON], capture_output=True, text=True)
    if out.returncode:
        sys.exit(out.stdout + out.stderr)
    for k, v in (kv.split('=', 1) for kv in out.stdout.split()[1:]):
        os.environ[k] = v
REFS = os.environ.get('REFS', S + ('/refs_proton/' + PROTON if PROTON else '/refs'))
D = ':98'
FRAMES = int(os.environ.get('FRAMES', 5))
INTERVAL = float(os.environ.get('INTERVAL', 1.0))
SETTLE = float(os.environ.get('SETTLE', 4.0))
TIMEOUT = float(os.environ.get('SWITCH_TIMEOUT', 30))
RETRIES = int(os.environ.get('RETRIES', 3))

# Wine must only see the isolated :98, not the desktop session (wayland-0, D-Bus) in the shared runtime dir
env = {k: v for k, v in os.environ.items() if k not in ('WAYLAND_DISPLAY', 'WAYLAND_SOCKET', 'DBUS_SESSION_BUS_ADDRESS')}
env = dict(env, XDG_RUNTIME_DIR=S + '/run', WINEPREFIX=os.environ.get('WE_PREFIX', S + '/wineprefix'), DISPLAY=D, WINEDEBUG='-all', DXVK_LOG_PATH=S,
           PULSE_SERVER=f'unix:{S}/run/no-pulse', PIPEWIRE_REMOTE=f'{S}/run/no-pipewire', ALSA_CONFIG_PATH=S + '/run/asound-null.conf')
if os.environ.get('WE_PULSE_SERVER'):
    # a private sink (wine/audio_sink.sh) whose monitor WE captures for the spectrum, never the desktop's server
    env['PULSE_SERVER'] = os.environ['WE_PULSE_SERVER']
    env['PULSE_COOKIE'] = os.environ.get('WE_PULSE_COOKIE', '')
# Debian keeps the 64-bit loader out of PATH, Fedora's wine is the wow64 build
WINE = '/usr/lib/wine/wine64' if os.path.exists('/usr/lib/wine/wine64') else shutil.which('wine')
WINESERVER = '/usr/lib/wine/wineserver' if os.path.exists('/usr/lib/wine/wineserver') else shutil.which('wineserver')
if os.environ.get('WE_WINE_DIR'):
    WINE = os.environ['WE_WINE_DIR'] + '/bin/wine'
    WINESERVER = os.environ['WE_WINE_DIR'] + '/bin/wineserver'
we_proc = None
log = None


# no core files: the sandbox shares the desktop's user and its crash handler picks them up
resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

def winpath(p):
    return 'Z:' + p.replace('/', '\\')


def grab(m):
    s = m.grab({'left': 0, 'top': 0, 'width': 1920, 'height': 1080})
    return Image.frombytes('RGB', s.size, s.rgb)


def small(img):
    return np.asarray(img.crop((4, 30, 1920, 1080)).resize((240, 131))).astype(np.float32)


def hide_ui():
    d = xdisplay.Display(D)
    root = d.screen().root

    def walk(w):
        # windows can disappear while walking the tree
        try:
            children = w.query_tree().children
        except Exception:
            return
        for c in children:
            yield c
            yield from walk(c)
    for w in walk(root):
        try:
            if w.get_wm_name() == 'Wallpaper UI':
                w.unmap()
        except Exception:
            pass
    try:
        top = root.query_tree().children
    except Exception:
        top = []
    for w in top:
        try:
            g = w.get_geometry()
            if w.get_attributes().map_state == 2 and min(g.width, g.height) <= 20 and (g.width, g.height) != (1, 1):
                w.unmap()
        except Exception:
            pass
    d.sync()
    d.close()


def check_version():
    """bin/ is a link into the Steam install: after an update the copied exe no longer fits it and WE runs no scene scripts"""
    root = S + '/' + os.environ.get('WE_INSTALL', 'we28')
    live = os.path.join(os.path.dirname(os.path.realpath(root + '/bin')), 'version.json')
    own = root + '/version.json'
    if not os.path.exists(live) or not os.path.exists(own):
        return
    have, want = (json.load(open(f)).get('version') for f in (own, live))
    if have != want:
        sys.exit(f'{root} has wallpaper64.exe {have} but bin/ is {want}: copy wallpaper64.exe and version.json from {os.path.dirname(live)}')


def start_we(first):
    global we_proc, log
    check_version()
    subprocess.run([WINESERVER, '-k'], env=env, stderr=subprocess.DEVNULL)
    time.sleep(1)
    log = open(S + '/we_run_last.log', 'w')
    we_proc = subprocess.Popen([WINE, 'wallpaper64.exe', '-control', 'openWallpaper', '-file', winpath(first),
                                '-monitor', '0', '-playInWindow', '-silent'] + os.environ.get('WE_EXTRA_ARGS', '').split(), cwd=S + '/' + os.environ.get('WE_INSTALL', 'we28'), env=env,
                               stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True)


def wait_rendered(m, t0, timeout):
    """until the window isn't a flat colour any more, or timeout"""
    while time.time() - t0 < timeout:
        hide_ui()
        if small(grab(m)).std() > 3:
            return True
        time.sleep(0.3)
    return False


def item_file(id_, info):
    if info.get('type') == 'scene':
        # "file" is scene.json, or gifscene.json for gif scenes, packed into the .pkg of the same name
        name = info.get('file') or 'scene.json'
        pkg = os.path.join(W, id_, os.path.splitext(name)[0] + '.pkg')
        return pkg if os.path.exists(pkg) else os.path.join(W, id_, name)
    return os.path.join(W, id_, 'project.json')


def main():
    import glob
    db = json.load(open(LIB + '/features.json'))
    ids = sys.argv[1:] or sorted(db)
    if not os.environ.get('FORCE'):
        ids = [i for i in ids if os.path.exists(i) or not glob.glob(f'{REFS}/{i}/f*.png')]
    out_root = REFS
    files = []
    for n, i in enumerate(ids):
        if os.path.exists(i):
            path = os.path.abspath(i)
            if os.path.isdir(path):
                # a test project opens its own "file" (index.html for a web project), else scene.json
                project = os.path.join(path, 'project.json')
                name = json.load(open(project)).get('file', 'scene.json') if os.path.exists(project) else 'scene.json'
                files.append(os.path.join(path, name))
            else:
                files.append(path)
            ids[n] = os.path.basename(path if os.path.isdir(path) else os.path.dirname(path))
        else:
            files.append(item_file(i, db.get(i, {}).get('info', {})))
    subprocess.run(['bash', HERE + '/we_display.sh'], stdout=subprocess.DEVNULL, check=True)
    with mss.MSS(display=D) as m:
        for n, f in enumerate(files):
            id_ = ids[n]
            out = os.path.join(out_root, id_)
            os.makedirs(out, exist_ok=True)
            for old in os.listdir(out):
                os.remove(os.path.join(out, old))
            t0 = time.time()
            # scenes with video textures sometimes never get past a flat first frame under Wine, a new
            # instance usually does
            for attempt in range(RETRIES):
                start = time.time()
                start_we(f)
                while time.time() - start < 10 and small(grab(m)).std() > 3:
                    time.sleep(0.2)
                ok = wait_rendered(m, start, TIMEOUT)
                if ok:
                    break
            time.sleep(SETTLE)
            hide_ui()
            t1 = time.time()
            last = None
            for i in range(FRAMES):
                last = grab(m)
                last.save('%s/f%03d_%.1f.png' % (out, i, time.time() - t1))
                time.sleep(INTERVAL)
            log.flush()
            try:
                with open(S + '/we_run_last.log', errors='replace') as src, open(out + '/we.log', 'w') as dst:
                    dst.write(src.read()[-20000:])
            except OSError:
                pass
            print(f'we {id_} {FRAMES} frames{"" if ok else " (still flat)"} {time.time() - t0:.1f}s', flush=True)
    subprocess.run([WINESERVER, '-k'], env=env, stderr=subprocess.DEVNULL)


if __name__ == '__main__':
    main()

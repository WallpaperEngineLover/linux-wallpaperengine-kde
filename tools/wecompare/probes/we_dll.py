"""wallpaperui.dll of WE 2.9 called under Wine through tools/wecompare/wine/sheet_driver.c, for the probes next to this file."""
import os
import shutil
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
LIVE = os.environ.get('WE_LIVE_DIR', os.path.expanduser('~/.local/share/we_live'))
DLL = os.environ.get('WE_WALLPAPERUI', LIVE + '/we29/bin/wallpaperui.dll')
WINE = os.environ.get('WE_WINE', os.path.expanduser('~/.local/share/wine11/opt/wine-stable/bin/wine'))
PREFIX = os.environ.get('WE_PREFIX', os.path.expanduser('~/.local/share/we_live/wineprefix11'))
MINGW = os.environ.get('MINGW_CC', shutil.which('x86_64-w64-mingw32-gcc')
                       or os.path.expanduser('~/.local/share/mingw-root/usr/bin/x86_64-w64-mingw32-gcc'))


def windows(path):
    return 'Z:' + os.path.abspath(path).replace('/', '\\')


def build_driver(exe):
    subprocess.run([MINGW, '-O1', '-o', exe, HERE + '/../wine/sheet_driver.c'], check=True)


def run_driver(exe, request, **options):
    env = dict(os.environ, WINEDEBUG='-all', WINEPREFIX=PREFIX)
    return subprocess.run([WINE, exe, windows(DLL), windows(request)], env=env, capture_output=True, **options)

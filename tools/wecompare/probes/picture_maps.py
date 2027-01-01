#!/usr/bin/env python3
"""The maps the Quick Effects read out of a picture (Editor/PictureMaps) against the real resourcecompiler64 under Wine.

    LWE_ONNXRUNTIME=/path/libonnxruntime.so picture_maps.py <picture> [work dir]

Prints the mean and the largest difference (0 - 255) per map. Last run (2026-12-26, ONNX Runtime 1.28.0 like WE's), 14 pictures
from 255 x 149 to 2561 x 1437, odd sizes and portrait too: every map the same, one depth map with 4 pixels 1 apart. ONNX
Runtime 1.32 answers a little differently (single steps).
"""
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

from we_dll import windows

ROOT = os.path.dirname(os.path.abspath(__file__)) + '/../../..'
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
TOOL = os.environ.get('LWE_EDITOR_TOOL', ROOT + '/build/output/lwe-editor-tool')
LIVE = os.environ.get('WE_LIVE_DIR', os.path.expanduser('~/.local/share/we_live'))


def compiler(*args):
    env = {k: v for k, v in os.environ.items() if k not in ('WAYLAND_DISPLAY', 'DBUS_SESSION_BUS_ADDRESS')}
    env.update(PWD=LIVE + '/we29/bin', WINEPREFIX=LIVE + '/wineprefix', WINEDEBUG='-all', DISPLAY='', XDG_RUNTIME_DIR=LIVE + '/run',
               WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml=d')
    wine = next(w for w in (shutil.which('/usr/lib/wine/wine64'), shutil.which('wine64'), shutil.which('wine')) if w)
    subprocess.run([wine, 'resourcecompiler64.exe', *args], cwd=LIVE + '/we29/bin', env=env, timeout=100,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    picture = sys.argv[1]
    work = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else tempfile.mkdtemp()
    os.makedirs(work, exist_ok=True)
    png = work + '/picture.png'
    Image.open(picture).convert('RGB').save(png)
    real = {name: f'{work}/we_{name}.png' for name in ('depth', 'feathered', 'skymask', 'skytexture')}
    # maps of an earlier picture must not pass for this one's
    for old in (*real.values(), *(f'{work}/ours/{name}.png' for name in real)):
        if os.path.exists(old):
            os.unlink(old)
    subprocess.run([TOOL, 'maps', ASSETS, png, work + '/ours', '2'], check=True)
    compiler('-generateDepthMap', '-src', windows(png), '-dst', windows(real['depth']), '-blurSize', '0',
             '-outlineCompensationPercent', '2', '-autoContrast', '1', '-invertDepth', '0', '-quality', '0')
    compiler('-generateSegmentation', '-i', windows(png), '-o', windows(real['feathered']), '-classes', '[2]',
             '-feather', '0.05', '-topStrength', '0.5')
    compiler('-generateSegmentation', '-i', windows(png), '-o', windows(real['skymask']), '-classes', '[2]',
             '-texture', windows(real['skytexture']), '-bounds', windows(work + '/we_bounds.json'),
             '-inpaintErosion', '0.05')
    failed = False
    for name, path in real.items():
        ours = f'{work}/ours/{name}.png'
        if not os.path.exists(path) or not os.path.exists(ours):
            print(name, 'missing:', 'WE' if not os.path.exists(path) else 'ours')
            failed = failed or os.path.exists(path) != os.path.exists(ours)
            continue
        a, b = (np.asarray(Image.open(p).convert('RGB'), np.int32) for p in (ours, path))
        if a.shape != b.shape:
            print(name, 'size', a.shape, b.shape)
            failed = True
            continue
        difference = np.abs(a - b)
        print(f'{name}: mean {difference.mean():.3f} largest {difference.max()}')
        failed = failed or difference.mean() > 2
    sys.exit(failed)


if __name__ == '__main__':
    main()

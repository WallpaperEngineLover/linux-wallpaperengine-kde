#!/usr/bin/env python3
"""Foreground Separation (Editor/AiSeparation) against WE 2.9's resourcecompiler64 -foregroundSeparation under Wine.

    LWE_ONNXRUNTIME=/path/libonnxruntime.so fgsep.py <picture> [work dir] [case ...]

Builds requests (prompt points, a box, painted marks, the fine-tuning settings, inpainting), sends them to the real
helper through tools/wecompare/wine/fgsep_driver.c (built with MinGW) and runs `lwe-editor-tool fgsep` on the same
JSON. Prints the differing mask pixels and the background difference per case (for the sheet cases also the
background layer's alpha and the depth fill mask). Last run (2026-12-21 afternoon), 864 x 864 picture (workshop
1145226442 preview.jpg) and the same picture made transparent around an ellipse (FGSEP_PINHOLES=0 leaves out its three
2 x 2 holes): all 28 cases give WE's masks, layers and fill masks exactly; inpainted pixels at most 1 apart.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

from we_dll import windows

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = HERE + '/../../..'
ASSETS = os.environ.get('LWE_ASSETS_DIR', '/workspace/SteamLibrary/steamapps/common/wallpaper_engine/assets')
TOOL = os.environ.get('LWE_EDITOR_TOOL', ROOT + '/build/output/lwe-editor-tool')
LIVE = os.environ.get('WE_LIVE_DIR', os.path.expanduser('~/.local/share/we_live'))
MINGW = os.environ.get('MINGW_CC', shutil.which('x86_64-w64-mingw32-gcc')
                       or os.path.expanduser('~/.local/share/mingw-root/usr/bin/x86_64-w64-mingw32-gcc'))


def cases(work, width, height):
    paint = Image.new('RGBA', (width, height), (0, 0, 0, 0))
    draw = ImageDraw.Draw(paint)
    draw.line([(width * 0.38, height * 0.49), (width * 0.49, height * 0.6)], fill=(255, 255, 255, 255),
              width=max(4, width // 48))
    draw.line([(width * 0.12, height * 0.12), (width * 0.35, height * 0.17)], fill=(0, 0, 0, 255),
              width=max(4, width // 48))
    draw.ellipse([width * 0.65, height * 0.81, width * 0.7, height * 0.86], fill=(0, 0, 0, 255))
    paint.save(work + '/paint.png')
    Image.new('RGBA', (width, height), (0, 0, 0, 0)).save(work + '/empty.png')
    under = Image.new('RGBA', (width, height), (0, 0, 0, 0))
    ImageDraw.Draw(under).ellipse([width * 0.3, height * 0.3, width * 0.42, height * 0.45], fill=(255, 255, 255, 200))
    under.save(work + '/under.png')
    point = [dict(x=0.5, y=0.5, foreground=True)]
    plain = dict(maskBias=0, maskSmoothing=0, fillGaps=0)
    made = {
        'point': dict(points=point, **plain),
        'defaults': dict(points=point, maskBias=-1, maskSmoothing=1, fillGaps=10),
        'grown': dict(points=point, maskBias=3, maskSmoothing=4, fillGaps=40),
        'shrunk': dict(points=point, maskBias=-4, maskSmoothing=2, fillGaps=0),
        'paint': dict(mask='paint.png', points=[], **plain),
        'paint_defaults': dict(mask='paint.png', points=[], maskBias=-1, maskSmoothing=1, fillGaps=10),
        'box': dict(points=[], hasBoundingBox=True, boundingBoxX0=0.2, boundingBoxY0=0.25, boundingBoxX1=0.62,
                    boundingBoxY1=0.65, **plain),
        'marks_only': dict(mask='paint.png', points=[], calcSegmentation=False, **plain),
        'inpaint': dict(mask='paint.png', points=[], calcSegmentation=False, inpaintBackground=True, **plain),
        'detail_out': dict(points=point, detail=30, **plain),
        'detail_in': dict(points=point, detail=-30, **plain),
        'detail_full': dict(points=point, detail=100, detailSensitivity=80, **plain),
        'detail_full_in': dict(points=point, detail=-100, detailSensitivity=20, **plain),
        'detail_mid': dict(points=point, detail=60, detailSensitivity=0, **plain),
        'sheet': dict(points=point, sheet=True, maskBias=1, maskSmoothing=1, fillGaps=10),
        'sheet_amount0': dict(points=point, sheet=True, underlapAmount=0, **plain),
        'sheet_amount25': dict(points=point, sheet=True, underlapAmount=25, **plain),
        'sheet_amount75': dict(points=point, sheet=True, underlapAmount=75, **plain),
        'sheet_amount100': dict(points=point, sheet=True, underlapAmount=100, **plain),
        'sheet_limb': dict(points=point, sheet=True, backgroundLimb=True, **plain),
        'sheet_limb30': dict(points=point, sheet=True, backgroundLimb=True, underlapAmount=30, **plain),
        'sheet_under': dict(points=point, sheet=True, underlapMask='under.png', **plain),
        'sheet_inpaint': dict(points=point, sheet=True, inpaintBackground=True, **plain),
        'sheet_inpaint_limb': dict(points=point, sheet=True, backgroundLimb=True, inpaintBackground=True, **plain),
        'sheet_inpaint_under': dict(points=point, sheet=True, underlapMask='under.png', underlapAmount=20,
                                    inpaintBackground=True, **plain),
        'transparent_point': dict(points=point, sheetpicture=True, **plain),
        'transparent_noauto': dict(points=point, sheetpicture=True, automaticPaintPrompts=False, **plain),
        'sheet_marks': dict(mask='paint.png', points=[], sheet=True, calcSegmentation=False,
                            inpaintBackground=True, **plain),
    }
    return made


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    work = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else tempfile.mkdtemp()
    wanted = sys.argv[3:]
    os.makedirs(work, exist_ok=True)
    picture = work + '/picture.png'
    Image.open(sys.argv[1]).convert('RGBA').save(picture)
    width, height = Image.open(picture).size
    # a sheet picture: transparent outside an ellipse, a soft rim and a few pinholes inside
    sheet_picture = work + '/sheet_picture.png'
    cutout = Image.new('L', (width, height), 0)
    ImageDraw.Draw(cutout).ellipse([width * 0.08, height * 0.05, width * 0.92, height * 0.97], fill=255)
    rim = np.asarray(cutout).astype(np.float32)
    yy, xx = np.mgrid[0:height, 0:width]
    rim = np.where((xx > width * 0.8) & (rim > 0), 140, rim)
    for cx, cy in ((0.45, 0.52), (0.55, 0.47), (0.5, 0.58)) if os.environ.get('FGSEP_PINHOLES', '1') == '1' else ():
        rim[int(height * cy):int(height * cy) + 2, int(width * cx):int(width * cx) + 2] = 0
    sheet_rgba = np.asarray(Image.open(picture)).copy()
    sheet_rgba[..., 3] = rim.astype(np.uint8)
    Image.fromarray(sheet_rgba).save(sheet_picture)
    driver = work + '/fgsep_driver.exe'
    subprocess.run([MINGW, '-O2', '-municode', '-o', driver, ROOT + '/tools/wecompare/wine/fgsep_driver.c'], check=True)
    requests = []
    names = []
    for number, (name, extra) in enumerate(cases(work, width, height).items(), 1):
        if wanted and name not in wanted:
            continue
        request = dict(id=number, src=picture, mask=work + '/empty.png', underlapMask='', depthFillMask='',
                       stateId='probe', transparentBackground=False, calcSegmentation=True, inpaintBackground=False,
                       resetState=False, hasBoundingBox=False, boundingBoxX0=0, boundingBoxY0=0, boundingBoxX1=0,
                       boundingBoxY1=0, maskInfluence=50, automaticPaintPrompts=True, detail=0, detailSensitivity=50)
        sheet = extra.pop('sheet', False)
        if extra.pop('sheetpicture', False):
            request['src'] = sheet_picture
        request.update(extra)
        if sheet:
            request.update(src=sheet_picture, transparentBackground=True)
            request.setdefault('underlapAmount', 50)
            request.setdefault('backgroundLimb', False)
            request['depthFillMask'] = work + f'/we_{name}_fill.png'
        if 'mask' in extra:
            request['mask'] = work + '/' + extra['mask']
        if extra.get('underlapMask'):
            request['underlapMask'] = work + '/' + extra['underlapMask']
        # pictures of an earlier run must not pass for this one's
        for side in ('we', 'ours'):
            for part in ('fg', 'bg', 'fill'):
                if os.path.exists(f'{work}/{side}_{name}_{part}.png'):
                    os.unlink(f'{work}/{side}_{name}_{part}.png')
        ours = dict(request)
        json.dump(ours, open(f'{work}/{name}.json', 'w'))
        for key in ('src', 'mask', 'underlapMask', 'depthFillMask'):
            if request[key]:
                request[key] = windows(request[key])
        request['foreground'] = windows(f'{work}/we_{name}_fg.png')
        request['background'] = windows(f'{work}/we_{name}_bg.png')
        requests.append(json.dumps(request))
        names.append((name, sheet))
    open(work + '/requests.txt', 'w').write('\n'.join(requests) + '\n')
    env = {k: v for k, v in os.environ.items() if k not in ('WAYLAND_DISPLAY', 'DBUS_SESSION_BUS_ADDRESS')}
    env.update(WINEPREFIX=LIVE + '/wineprefix', WINEDEBUG='-all', DISPLAY='', XDG_RUNTIME_DIR=LIVE + '/run',
               WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml=d')
    wine = next(w for w in (shutil.which('wine'), shutil.which('wine64')) if w)
    subprocess.run([wine, driver, windows(LIVE + '/we29/bin'), windows(work + '/requests.txt')], env=env,
                   timeout=900, stderr=subprocess.DEVNULL)
    failed = False
    for name, sheet in names:
        subprocess.run([TOOL, 'fgsep', ASSETS, f'{work}/{name}.json', f'{work}/ours_{name}_fg.png',
                        f'{work}/ours_{name}_bg.png'] + ([f'{work}/ours_{name}_fill.png'] if sheet else []),
                       check=True)
        if not os.path.exists(f'{work}/we_{name}_fg.png'):
            print(f'{name:15s} WE wrote nothing')
            failed = True
            continue
        we = np.asarray(Image.open(f'{work}/we_{name}_fg.png').convert('RGBA'))[..., 3].astype(int)
        us = np.asarray(Image.open(f'{work}/ours_{name}_fg.png').convert('RGBA'))[..., 3].astype(int)
        wb = np.asarray(Image.open(f'{work}/we_{name}_bg.png').convert('RGB')).astype(int)
        ub = np.asarray(Image.open(f'{work}/ours_{name}_bg.png').convert('RGB')).astype(int)
        line = (f'{name:19s} mask pixels apart {int((we != us).sum()):6d}   background mean '
                f'{np.abs(wb - ub).mean():.4f} max {int(np.abs(wb - ub).max())}')
        if sheet:
            wa = np.asarray(Image.open(f'{work}/we_{name}_bg.png').convert('RGBA'))[..., 3].astype(int)
            ua = np.asarray(Image.open(f'{work}/ours_{name}_bg.png').convert('RGBA'))[..., 3].astype(int)
            line += f'   bg alpha apart {int((wa != ua).sum()):6d} max {int(np.abs(wa - ua).max())}'
            if os.path.exists(f'{work}/we_{name}_fill.png'):
                wf = np.asarray(Image.open(f'{work}/we_{name}_fill.png').convert('RGBA')).astype(int)
                uf = np.asarray(Image.open(f'{work}/ours_{name}_fill.png').convert('RGBA')).astype(int)
                line += f'   fill apart {int((wf != uf).any(axis=2).sum()):6d}'
            else:
                line += '   WE wrote no fill'
        print(line)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()

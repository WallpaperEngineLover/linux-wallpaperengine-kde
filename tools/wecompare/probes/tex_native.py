#!/usr/bin/env python3
"""rgba8888 textures that keep their levels as PNG / JPEG files, `croptransparent` and
`cropandresize`: ours against resourcecompiler64.

usage: tex_native.py <lwe-editor-tool> <work dir> [name filter]

Makes the pictures and their .tex-json files in the work dir, compiles each with both compilers and compares bytes.
"""
import json
import os
import pathlib
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

HERE = pathlib.Path(__file__).resolve().parent
IMPORT = {"bleedtransparentcolors": True, "clampuvs": True, "format": "rgba8888", "halfmip": True, "nonpoweroftwo": True}


def picture(rng, w, h, alpha):
    y, x = np.mgrid[0:h, 0:w]
    a = np.stack([(x * 3 + y) % 256, (y * 2) % 256, (x + 2 * y) % 256, np.full((h, w), 255)], -1)
    a[..., :3] = (a[..., :3] + rng.integers(-25, 25, (h, w, 3))).clip(0, 255)
    if alpha == "holes":
        a[..., 3] = np.where(((x // 13) + (y // 11)) % 4 == 0, 0, np.where(((x // 7) + (y // 5)) % 5 == 0, 1, 255))
    elif alpha == "frame":
        inside = (x >= w // 4) & (x < w * 3 // 4) & (y >= h // 5) & (y < h * 3 // 5)
        a[..., 3] = np.where(inside, np.where((x // 9 + y // 9) % 6 == 0, 120, 255), 0)
    return a.astype(np.uint8)


def crop_of(a, padding):
    ys, xs = np.nonzero(a[..., 3])
    return {"croptransparent": True, "croppadding": padding, "cropx0": int(xs.min()), "cropx1": int(xs.max()) + 1,
            "cropy0": int(ys.min()), "cropy1": int(ys.max()) + 1}


def cases(out):
    rng = np.random.default_rng(21)
    made = []

    def add(name, a, config, **save):
        file = out / name
        image = Image.fromarray(a if file.suffix == ".png" else a[..., :3], "RGBA" if file.suffix == ".png" else "RGB")
        image.save(file, **save)
        (out / (file.name + ".options.json")).write_text(json.dumps(config))
        made.append(file)

    for i, (w, h, alpha) in enumerate([(700, 500, "holes"), (333, 255, None), (1024, 1024, "holes"), (160, 120, "holes"),
                                       (100, 90, "holes"), (512, 512, None)]):
        add(f"png{i}_{w}x{h}.png", picture(rng, w, h, alpha), IMPORT)
    small = picture(rng, 100, 90, None)
    add("png_anysize.png", small, IMPORT | {"ignoresizefornativecompression": True})
    add("png_raw.png", picture(rng, 300, 200, "holes"), IMPORT | {"forcerawcompression": True})
    add("png_dxt5.png", picture(rng, 300, 200, "holes"), IMPORT | {"format": "dxt5"})
    add("png_dxt1.png", picture(rng, 300, 200, None), IMPORT | {"format": "dxt1"})
    for i, (w, h, padding, fmt) in enumerate([(600, 400, 0, "rgba8888"), (600, 400, 50, "rgba8888"),
                                              (640, 480, 500, "rgba8888"), (200, 150, 3, "rgba8888"),
                                              (501, 333, 7, "rgba8888"), (600, 400, 20, "dxt5"), (601, 402, 9, "dxt5")]):
        a = picture(rng, w, h, "frame")
        add(f"crop{i}_{w}x{h}_{padding}_{fmt}.png", a, IMPORT | {"format": fmt} | crop_of(a, padding))
    a = picture(rng, 600, 400, "frame")
    add("crop_off.png", a, IMPORT | crop_of(a, 5) | {"croptransparent": False})
    for i, (w, h, save) in enumerate([(640, 480, dict(quality=85)), (1000, 700, dict(quality=92, subsampling=0)),
                                      (301, 417, dict(quality=70)), (100, 90, dict(quality=90)),
                                      (800, 600, dict(quality=80, progressive=True))]):
        add(f"jpg{i}_{w}x{h}.jpg", picture(rng, w, h, None), IMPORT, **save)
    add("jpg_crop.jpg", picture(rng, 600, 400, None),
        IMPORT | {"croptransparent": True, "croppadding": 4, "cropx0": 100, "cropx1": 420, "cropy0": 60, "cropy1": 300})
    for i, (w, h, to, fmt) in enumerate([(700, 500, (320, 180), "rgba8888"), (640, 360, (320, 180), "rgba8888"),
                                         (300, 200, (640, 360), "rgba8888"), (333, 700, (256, 256), "dxt5"),
                                         (601, 402, (601, 402), "rgba8888"), (900, 400, (300, 500), "dxt5")]):
        add(f"cover{i}_{w}x{h}.png", picture(rng, w, h, "holes" if i % 2 else None),
            IMPORT | {"format": fmt, "cropandresize": True, "cropresizewidth": to[0], "cropresizeheight": to[1]})
    cover = {"cropandresize": True, "cropresizewidth": 320, "cropresizeheight": 180}
    add("cover_jpg.jpg", picture(rng, 640, 480, None), IMPORT | cover, quality=88)
    add("cover_and_crop.png", a, IMPORT | cover | crop_of(a, 5))
    add("cover_and_crop_off.png", a, IMPORT | cover | crop_of(a, 5) | {"croptransparent": False})
    for alpha in ("holes", None):
        add(f"png_column_{alpha}.png", picture(rng, 1, 60, alpha),
            IMPORT | {"ignoresizefornativecompression": True, "nomip": True})
    names = [f"seqframe{i}.png" for i in range(5)]
    for i, name in enumerate(names):
        a = picture(rng, 90, 70, "frame")
        a[..., 3] = np.roll(a[..., 3], i * 7, axis=1)
        if i:
            Image.fromarray(a, "RGBA").save(out / name)
        else:
            add(name, a, IMPORT | {"nomip": True, "nointerpolation": True, "imagesequence": names, "frameduration": 0.1})
    return made


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    tool, out = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    files = [f for f in cases(out) if len(sys.argv) < 4 or sys.argv[3] in f.name]

    def compile_both(file):
        options = str(file) + ".options.json"
        we, ours = pathlib.Path(str(file) + ".we.tex"), pathlib.Path(str(file) + ".ours.tex")
        if not we.exists():
            env = os.environ | ({"WE_COMPILE_SIBLINGS": "1"} if file.name.startswith("seq") else {})
            subprocess.run([HERE.parent / "wine/we_compile.sh", "tex", file, we, options], capture_output=True, env=env)
        ours.unlink(missing_ok=True)
        subprocess.run([tool, "tex", file, ours, options], capture_output=True)
        a = we.read_bytes() if we.exists() else b""
        b = ours.read_bytes() if ours.exists() else b""
        return file, a, b

    same = 0
    with ThreadPoolExecutor(3) as pool:
        results = list(pool.map(compile_both, files))
    for file, a, b in results:
        equal = bool(a) and a == b
        same += equal
        first = next((i for i, (p, q) in enumerate(zip(a, b)) if p != q), min(len(a), len(b)))
        print(f"{file.name:34} {'identical' if equal else f'DIFFERENT we {len(a)} ours {len(b)} first at {first}'}")
    print(f"{same} of {len(files)} identical")
    sys.exit(same != len(files))


main()

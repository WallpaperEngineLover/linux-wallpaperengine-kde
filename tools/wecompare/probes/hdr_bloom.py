#!/usr/bin/env python3
"""HDR bloom settings over Knight's background (scene_general.py's scene), live WE with post processing `ultra` against `--post-processing ultra`.

    hdr_bloom.py list
    hdr_bloom.py make <outdir> <case>
    hdr_bloom.py read <we frame> <ours png>

Every case is `bloom` + `hdr` with one of the `bloomhdr*` keys changed (strength, threshold, scatter, feather, iterations) or the
LDR `bloomtint`. `sweep/hdr_bloom_sweep.sh` (or `hdr_bloom_cases.sh <out> <cases>`) switches the rig's profile to `ultra` around the run. `read` prints\ntwo numbers: the plain difference (about 40, WE under Wine does not sRGB encode its FP16 swapchain) and the one against ours with the encoding taken off (noise).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import scene_general  # noqa: E402
from PIL import Image  # noqa: E402
import numpy as np  # noqa: E402

BASE = {"bloom": True, "hdr": True, "bloomhdrstrength": 2.0, "bloomhdrthreshold": 0.65, "bloomhdrscatter": 0.5, "bloomhdrfeather": 0.5,
        "bloomhdriterations": 8}
CASES = {
    "base": {},
    "strength_low": {"bloomhdrstrength": 0.5},
    "strength_high": {"bloomhdrstrength": 5.0},
    "threshold_low": {"bloomhdrthreshold": 0.1},
    "threshold_high": {"bloomhdrthreshold": 1.2},
    "scatter_low": {"bloomhdrscatter": 0.1},
    "scatter_high": {"bloomhdrscatter": 0.95},
    "feather_zero": {"bloomhdrfeather": 0.0},
    "feather_one": {"bloomhdrfeather": 1.0},
    "iterations_2": {"bloomhdriterations": 2},
    "iterations_4": {"bloomhdriterations": 4},
    "iterations_12": {"bloomhdriterations": 12},
    "tint": {"bloomtint": "1 0.4 0.2"},
}


DEFAULTS = {"bloom": True, "hdr": True}
CASES0 = {
    "d_default": {},
    "d_strength_4": {"bloomhdrstrength": 4.0},
    "d_threshold_05": {"bloomhdrthreshold": 0.5},
    "d_scatter_06": {"bloomhdrscatter": 0.6},
    "d_feather_05": {"bloomhdrfeather": 0.5},
    "d_iterations_4": {"bloomhdriterations": 4},
}


def make(out, case):
    if case in CASES0:
        scene_general.make(out, dict(DEFAULTS, **CASES0[case]))
    else:
        scene_general.make(out, dict(BASE, **CASES[case]))


def read(we_path, ours_path):
    we = Image.open(we_path).convert('RGB')
    we = we.crop((4, 30, we.width, we.height)).resize((1916, 1050))
    ours = Image.open(ours_path).convert('RGB').crop((0, 0, 1916, 1050))
    a, b = np.asarray(we).astype(float), np.asarray(ours).astype(float)
    d = np.abs(a - b)
    # WE under Wine/DXVK presents its FP16 scRGB swapchain as it is, without the sRGB encoding Windows applies on an SDR display (which is what
    # this engine does): with `ultra` the Wine frame equals ours with the encoding taken off (0.2 to 0.3 in all 19 cases of 2026-11-24)
    x = b / 255.0
    linear = np.where(x <= 0.04045, x / 12.92, ((x + 0.055) / 1.055) ** 2.4) * 255
    print('mean diff %.3f  big %.4f  max %.0f   against ours without the sRGB encoding %.3f' % (d.mean(), (d.max(2) > 30).mean(), d.max(), np.abs(a - linear).mean()))


if __name__ == '__main__':
    if sys.argv[1:2] == ['list']:
        print(' '.join(list(CASES0) + list(CASES)))
    elif len(sys.argv) == 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        read(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)

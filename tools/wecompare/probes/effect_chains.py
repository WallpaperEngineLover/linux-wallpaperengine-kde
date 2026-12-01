#!/usr/bin/env python3
"""Effect chains and hidden effects on one layer, in live WE and in this engine (effects_static.py's tiles: several effects of one layer).

    effect_chains.py make <outdir> [case]
    effect_chains.py read <we frame> <ours png>         one line per tile

`a+b` is the effect a followed by b on the same layer, a trailing `!` an effect with `visible: false`. The constants are a third of
the way into each range (speeds 0), so the order of the effects matters and a hidden one must leave no trace.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import effects_static  # noqa: E402

TILES = ['blur+tint', 'tint+blur', 'blur+twirl', 'twirl+blur', 'chromaticaberration+blur', 'blur+chromaticaberration', 'tint+twirl+blur',
         'edgedetection+tint', 'tint+edgedetection', 'fisheye+twirl', 'twirl+fisheye', 'opacity+tint', 'blur+opacity', 'skew+blur',
         'blur+skew', 'transform+blur', 'perspective+tint', 'tint!+twirl', 'blur!+tint', 'twirl+tint!']

if __name__ == '__main__':
    if len(sys.argv) in (3, 4) and sys.argv[1] == 'make':
        effects_static.make(sys.argv[2], TILES)
    elif len(sys.argv) == 4 and sys.argv[1] == 'read':
        effects_static.read(sys.argv[2], sys.argv[3], os.path.dirname(sys.argv[3]).replace('/ours', '/scenes') + '/' + os.path.basename(sys.argv[3])[:-4])
    else:
        sys.exit(__doc__)

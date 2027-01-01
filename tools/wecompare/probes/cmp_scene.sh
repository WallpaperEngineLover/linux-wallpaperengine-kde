#!/bin/bash
# usage: SP=<dir holding the scenes> cmp_scene.sh <scene dir name under $SP> : renders it in live WE and in this engine and prints
# the whole picture difference (mean, share of pixels off by more than 30, max); writes $SP/cmp_<name>.png (WE | ours)
# FORCE=1 re-renders an existing WE frame set; ours renders at FPS=${FPS:-15} like the rig's WE (config fps 15), jiggle physics depends on the frame time
SP=$(realpath "${SP:?set SP to the folder with the scene directories}") || exit 1
cd "$(dirname "$0")/.." || exit 1
n=$1
python3 render_we.py $SP/$n 2>&1 | tail -1 > /dev/null
FPS=${FPS:-15} LWE_WORKSHOP_DIR=$SP JOBS=1 ./render_ours.sh $SP/cmp_ours $n > /dev/null 2>&1
python3 - $SP $n <<'PY'
import os,sys,glob
from PIL import Image
import numpy as np
SP,n=sys.argv[1],sys.argv[2]
we=Image.open(sorted(glob.glob(os.path.join(os.environ.get('WE_LIVE_DIR', os.path.expanduser('~/.local/share/we_live')), f'refs/{n}/f00*.png')))[-1]).convert('RGB').crop((4,30,1920,1080)).resize((1916,1050))
o=Image.open(f'{SP}/cmp_ours/{n}.png').convert('RGB').crop((0,0,1916,1050))
a,b=np.asarray(we).astype(float),np.asarray(o).astype(float)
d=np.abs(a-b); print(n,'mean %.3f big %.4f max %.0f'%(d.mean(),(d.max(2)>30).mean(),d.max()))
Image.fromarray(np.hstack([np.asarray(we.resize((958,525))),np.asarray(o.resize((958,525)))])).save(f'{SP}/cmp_{n}.png')
PY

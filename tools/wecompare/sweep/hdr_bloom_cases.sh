#!/bin/bash
# hdr_bloom_cases.sh <out dir> <cases...>: probes/hdr_bloom.py cases through probe_cases.sh with the rig's WE profile on post processing `ultra`
# (config.json backed up and put back) and ours with --post-processing ultra.
OUT=$1; shift
HERE=$(cd "$(dirname "$0")" && pwd)
CFG=$HOME/.local/share/we_live/we28/config.json
cp "$CFG" "$CFG.before_hdr_bloom"
python3 - "$CFG" <<'PY'
import json, sys
c = json.load(open(sys.argv[1]))
c['claude']['general']['user']['postprocessing'] = 'ultra'
json.dump(c, open(sys.argv[1], 'w'), indent=1)
PY
OURS_ARGS="--post-processing ultra" $HERE/probe_cases.sh "$OUT" hdr_bloom.py "$@"
cp "$CFG.before_hdr_bloom" "$CFG"

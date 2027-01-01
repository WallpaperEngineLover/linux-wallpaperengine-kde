#!/bin/bash
# hdr_bloom_cases.sh <out dir> <cases...>: probes/hdr_bloom.py cases through probe_cases.sh with the rig's WE profile on post processing `ultra`
# (with_we_config.py puts config.json back, also after a run that was broken off) and ours with --post-processing ultra.
OUT=$1; shift
HERE=$(cd "$(dirname "$0")" && pwd)
OURS_ARGS="--post-processing ultra" python3 "$HERE/../with_we_config.py" --install "${WE_INSTALL:-we28}" general.user.postprocessing=ultra -- \
    bash "$HERE/probe_cases.sh" "$OUT" hdr_bloom.py "$@"

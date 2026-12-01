#!/bin/bash
# second part of the 2026-11-24 queue: waits for queue_2026_11_24.sh, then the particle statistics (cone cells included)
HERE=$(cd "$(dirname "$0")" && pwd); cd "$HERE/.." || exit 1
B=$HOME/.local/share/we_live
until grep -q 'queue finished' $B/queue_2026_11_24.log; do sleep 60; done
echo "$(date +%H:%M:%S) start stats" >> $B/queue_2026_11_24.log
bash sweep/probe_cases.sh $B/sweep_stats_2026_11_24 particles_stats.py all > $B/sweep_stats_2026_11_24.run.log 2>&1
echo "$(date +%H:%M:%S) end stats" >> $B/queue_2026_11_24.log

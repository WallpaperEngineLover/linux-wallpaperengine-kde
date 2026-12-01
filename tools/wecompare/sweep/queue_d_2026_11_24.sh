#!/bin/bash
# queue D of 2026-11-24: waits for the material shaders stage, then WE's HDR scene with post processing `enabled` (is `ultra` taking
# effect in the rig?), then the rest (chains, particle cells, statistics, WE-authored scenes)
HERE=$(cd "$(dirname "$0")" && pwd); cd "$HERE/.." || exit 1
B=$HOME/.local/share/we_live
note() { echo "$(date +%H:%M:%S) $* pids=$(cat /sys/fs/cgroup/pids.current) zombies=$(ps -eo stat | grep -c '^Z')" >> $B/queue_2026_11_24.log; }
stage() { name=$1; shift; note "start $name"; "$@" > $B/sweep_${name}_2026_11_24.run.log 2>&1; note "end $name"; }
until grep -q ALLDONE $B/sweep_matshaders_2026_11_24/results.txt 2>/dev/null; do sleep 10; done
stage hdrpp env REFS=$B/refs_hdr_enabled bash sweep/probe_cases.sh $B/sweep_hdrpp_2026_11_24 hdr_bloom.py d_default
stage chains bash sweep/probe_cases.sh $B/sweep_chains_2026_11_24 effect_chains.py all
rm -rf $B/particle_set7_src; python3 probes/particle_ops.py make $B/particle_set7_src --set7
stage set7 bash sweep/scene_dirs_sweep.sh $B/sweep_set7_2026_11_24 particle_set7=$B/particle_set7_src
specs=()
while read d; do
  n=$(echo "$d" | tr '/' '_')
  case "$n" in scenes_particleelementpreviews_alphafade|scenes_particleelementpreviews_alpharandom|scenes_particleelementpreviews_angularmovement|scenes_particleelementpreviews_angularvelocityrandom|scenes_particleelementpreviews_boxrandom|scenes_particleelementpreviews_capvelocity|scenes_particleelementpreviews_collisionplane) continue;; esac
  specs+=("$n=@$d")
done < $B/sweep_assets_2026_11_24/list.txt
stage stats bash sweep/probe_cases.sh $B/sweep_stats_2026_11_24 particles_stats.py all
stage assets bash sweep/scene_dirs_sweep.sh $B/sweep_assets_2026_11_24 "${specs[@]}"
note "queue D finished"

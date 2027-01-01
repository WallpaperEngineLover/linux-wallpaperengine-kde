#!/bin/bash
# queue C of 2026-11-24: waits for the running HDR bloom stage, then the effect quad variants, HDR bloom around the defaults, and the rest
HERE=$(cd "$(dirname "$0")" && pwd); cd "$HERE/.." || exit 1
B=$HOME/.local/share/we_live
note() { echo "$(date +%H:%M:%S) $* pids=$(cat /sys/fs/cgroup/pids.current) zombies=$(ps -eo stat | grep -c '^Z')" >> $B/queue_2026_11_24.log; }
stage() { name=$1; shift; note "start $name"; "$@" > $B/sweep_${name}_2026_11_24.run.log 2>&1; note "end $name"; }
until grep -q ALLDONE $B/sweep_hdrbloom_2026_11_24/results.txt 2>/dev/null; do sleep 10; done
until python3 -c "import getpass,json,sys; sys.exit(0 if json.load(open('$B/we28/config.json'))[getpass.getuser()]['general']['user']['postprocessing'] == 'enabled' else 1)"; do sleep 5; done
note "hdrbloom ended"
stage quad4 bash sweep/probe_cases.sh $B/sweep_quad4_2026_11_24 effect_quad.py mid last first none
stage hdr0 bash sweep/hdr_bloom_cases.sh $B/sweep_hdr0_2026_11_24 d_default d_strength_4 d_threshold_05 d_scatter_06 d_feather_05 d_iterations_4
stage matshaders bash sweep/probe_cases.sh $B/sweep_matshaders_2026_11_24 material_shaders.py all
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
note "queue C finished"

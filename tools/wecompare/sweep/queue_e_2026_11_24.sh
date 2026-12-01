#!/bin/bash
# queue E of 2026-11-24: after the WE-authored scenes and their review: turbulent velocity `forward` / `right` (moving particles as statistics at 4.5 s)
# and camera paths (`timestamp` keys, several paths, camerafade) through phase_scan
HERE=$(cd "$(dirname "$0")" && pwd); cd "$HERE/.." || exit 1
B=$HOME/.local/share/we_live
note() { echo "$(date +%H:%M:%S) $* pids=$(cat /sys/fs/cgroup/pids.current) zombies=$(ps -eo stat | grep -c '^Z')" >> $B/queue_2026_11_24.log; }
until [ -e $B/sweep_assets_2026_11_24/review.done ]; do sleep 30; done
note "start motion"
STATS_SET=motion OURS_FPS=30 OURS_DELAY=135 bash sweep/probe_cases.sh $B/sweep_motion_2026_11_24 particles_stats.py all > $B/sweep_motion_2026_11_24.run.log 2>&1
note "end motion"
note "start camera"
bash sweep/scene_dirs_sweep.sh $B/sweep_camera_2026_11_24 cam_timestamps=$B/camera_path_src/timestamps cam_spread=$B/camera_path_src/spread cam_two_paths=$B/camera_path_src/two_paths cam_fade=$B/camera_path_src/fade > $B/sweep_camera_2026_11_24.run.log 2>&1
note "end camera"

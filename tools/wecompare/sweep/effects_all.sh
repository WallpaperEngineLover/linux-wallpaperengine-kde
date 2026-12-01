#!/bin/bash
# effects_all.sh <out dir>: effects_sweep.sh over every effect of the assets folder, both variants. About 70 minutes, one WE at a time.
OUT=$1
HERE=$(cd "$(dirname "$0")" && pwd)
ALL="blend blendgradient blur blurprecise blurradial chromaticaberration cloudmotion clouds colorkey cursorripple depthparallax edgedetection
 filmgrain fire fisheye fluidsimulation foliagesway glitter godrays iris lightshafts localcontrast motionblur nitro opacity perspective pulse
 reflection refraction scroll shake shimmer shine skew spin swing tint transform twirl vhs watercaustics waterflow waterripple waterwaves xray"
$HERE/effects_sweep.sh "$OUT" constants $ALL
$HERE/effects_sweep.sh "$OUT" defaults $ALL

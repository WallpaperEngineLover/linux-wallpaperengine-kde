#!/bin/bash
# usage: SP=<scratch dir> puppet_sweep.sh <targets file: "<item> <object id> <model>" per line> <results file> [frame] [scale]
# puppet_item.py + cmp_scene.sh over every line, appends "<name> mean .. big .. max .. <model>" to the results file, DONE at the end
here=$(cd "$(dirname "$0")" && pwd)
SP=${SP:?}
frame=${3:-150}; scale=${4:-0.3}
while read item obj model; do
  n=sw_${item}_${obj}
  rm -rf "${SP:?}/${n:?}"
  if python3 $here/puppet_item.py make $SP/$n $item $obj $frame $scale >/dev/null 2>&1; then
    r=$(FORCE=1 SP=$SP $here/cmp_scene.sh $n 2>&1 | tail -1)
  else r="$n make failed"; fi
  echo "$r $model" >> $2
done < $1
echo DONE >> $2

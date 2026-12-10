# usage: repeat727.sh <binary> <out-dir> <runs>: the corpus outputs that differed in the #235 corpus diff (besides issue-i235)
B=$1; O=$2; N=${3:-8}; V=ev25/slice.sh
for r in $(seq 1 $N); do
  for st in grid snug; do
    bash $V $B $O ev25/std/overhang.obj overhang-$st-$r --support-material everywhere --support-material-style $st --brim-width 5 --brim-type outer_only &
    bash $V $B $O ev25/std/A_upsidedown.obj A_upsidedown-$st-$r --support-material everywhere --support-material-style $st --brim-width 5 --brim-type outer_only &
  done
  bash $V $B $O ev25/m/i234.3mf issue-i234-$r &
  wait
done

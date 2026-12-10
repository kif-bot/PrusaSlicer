# usage: rep731.sh <binary> <out-dir> <runs>: A_upsidedown with organic support at XY 0.01 and 0.05 mm, repeated
B=$1; O=$2; N=${3:-6}; V=ev25/slice.sh
for r in $(seq 1 $N); do
  for xy in 0.01 0.05; do
    bash $V $B $O ev25/std/A_upsidedown.obj A_upsidedown-xy$xy-$r --support-material everywhere --support-material-style organic --support-material-xy-spacing $xy --brim-width 5 --brim-type outer_only &
  done; wait
done

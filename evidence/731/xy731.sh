# usage: xy731.sh <binary> <out-dir>: standard models with organic support at small XY separations
B=$1; O=$2; V=ev25/slice.sh
for xy in 0.005 0.01 0.02 0.05; do
  for m in ev25/std/*.obj; do n=$(basename ${m%.*})-xy$xy
    bash $V $B $O $m $n --support-material everywhere --support-material-style organic --support-material-xy-spacing $xy --brim-width 5 --brim-type outer_only &
  done; wait
done

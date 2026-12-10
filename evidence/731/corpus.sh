# usage: corpus.sh <binary> <out-dir>
# Issue projects as they are, plus standard models with snug / grid / organic support, with brim.
B=$1; O=$2; V=ev25/slice.sh
for m in ev25/m/i2*.3mf; do n=$(basename ${m%.*}); bash $V $B $O $m $n & done; wait
for st in snug grid organic; do
  for m in ev25/std/*.obj; do n=$(basename ${m%.*})-$st
    bash $V $B $O $m $n --support-material everywhere --support-material-style $st --brim-width 5 --brim-type outer_only &
  done; wait
  for m in ev25/std/{overhang,frog_legs,ipadstand}.obj; do n=$(basename ${m%.*})-$st-bp
    bash $V $B $O $m $n --support-material everywhere --support-material-style $st --support-material-buildplate-only --brim-width 3 &
  done; wait
done

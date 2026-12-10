#!/bin/bash
# #707: boundary of the base of #96 along +X and +Y (away from the tree), -2..+5 mm in 0.1 mm steps.
# Prints the number of colliding verdicts out of 10 per position (seed 0 = the dump as given,
# seeds 1..9 = +-5e-6 mm vertex noise) and the first position where none of them collides.
# Usage: exp3.sh <seqreplay binary> <dump> <base id> <label>
R=$1; D=$2; B=$3; T=$4
for axis in X Y; do
  line="$T $axis:"; first=""
  for k in $(seq -20 1 50); do
    d=$((k * 100000)); [ $axis = X ] && sh="$B $d 0" || sh="$B 0 $d"
    c=0
    v=$(SEQ_REPLAY_SHIFT="$sh" $R $D); [ "$v" != "verdict none" ] && c=1
    for s in $(seq 1 9); do v=$(SEQ_REPLAY_JITTER="$s 5" SEQ_REPLAY_SHIFT="$sh" $R $D); [ "$v" != "verdict none" ] && c=$((c+1)); done
    line="$line $c"
    [ $c = 0 ] && [ -z "$first" ] && first=$(awk -v k=$k 'BEGIN{printf "%+.1f", k/10}')
  done
  echo "$line"; echo "$T $axis first position without a collision: ${first:-beyond +5.0} mm"
done

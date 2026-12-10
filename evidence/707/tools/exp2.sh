#!/bin/bash
# #707: boundary of the base along X and Y (0.1 mm steps, -2..+2 mm), decimated and exact hulls,
# plus the share of colliding verdicts under +-5e-6 mm noise at each position (20 seeds).
# Usage: exp2.sh <seqreplay binary> <dump> <base id>
R=$1; D=$2; B=$3
for axis in X Y; do
  for mode in dec nodec noise; do
    line="$axis $mode:"
    for k in $(seq -20 1 20); do
      d=$((k * 100000)); [ $axis = X ] && sh="$B $d 0" || sh="$B 0 $d"
      case $mode in
        dec)   v=$(SEQ_REPLAY_SHIFT="$sh" $R $D); [ "$v" = "verdict none" ] && line="$line -" || line="$line C";;
        nodec) v=$(SEQ_REPLAY_NODECIMATE=1 SEQ_REPLAY_SHIFT="$sh" $R $D); [ "$v" = "verdict none" ] && line="$line -" || line="$line C";;
        noise) c=0; for s in $(seq 1 20); do v=$(SEQ_REPLAY_JITTER="$s 5" SEQ_REPLAY_SHIFT="$sh" $R $D); [ "$v" != "verdict none" ] && c=$((c+1)); done; line="$line $c";;
      esac
    done
    echo "$line"
  done
done

#!/bin/bash
# usage: ev855/mklist.sh > ev855/list.txt; one line per slice: model outname args...
# Every generated model as it is (profile defaults), then every model with each of the variants:
# scarf seam with a seam gap of -0.2 mm, 0 or 15 %, no scarf seam with -0.2 mm; wipe off or on; 2 or 3 perimeters.
for m in $(ls ev855/models); do
  n=${m%.*}
  echo "$m ${n}__base"
  for g in sneg:-0.2 s0:0 s15:15% nneg:-0.2; do
    k=${g%%:*}; v=${g#*:}
    scarf=""; [ "${k:0:1}" = s ] && scarf="--scarf-seam-placement everywhere"
    for w in 0 1; do
      wo=--wipe; [ $w = 0 ] && wo=--no-wipe
      for p in 2 3; do
        echo "$m ${n}__${k}_w${w}_p${p} $scarf --seam-gap-distance $v $wo --perimeters $p"
      done
    done
  done
done

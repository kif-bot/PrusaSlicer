#!/bin/bash
# Times its_convex_hull_2d_above() before and after the fix: the two test binaries copied by
# run_side.sh, run alternately 5 times each in the same job (run it on reserved cores). The meshes
# are the meshes of the source tree and the #96 project (the corpus boxes are all alike).
#   timing.sh <evidence dir>
set -u
EV=$(cd "$1" && pwd)
grep -v '/corpus/' "$EV/meshes.txt" > "$EV/meshes-timing.txt"
ls "$EV"/corpus/issue96-small-tree/*.stl >> "$EV/meshes-timing.txt"
ls "$EV"/corpus/c1-mixed10/m1.stl "$EV"/corpus/c1-mixed10/m2.stl >> "$EV/meshes-timing.txt"
rm -f "$EV"/out-*/timing-*.txt
for ROUND in 1 2 3 4 5; do
  for LABEL in before after; do
    HULL_MESHES=$EV/meshes-timing.txt HULL_TIMING=1 "$EV/tests-$LABEL" "[.hull_corpus]" > /dev/null \
      2> "$EV/out-$LABEL/timing-$ROUND.txt"
  done
done
echo "==> Done."

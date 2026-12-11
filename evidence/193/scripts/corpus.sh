#!/bin/bash
# #193 corpus: slice every project of in/ with the launcher given as $1 into out/<label $2>/.
L=$1; O=out/$2; mkdir -p $O/home
for p in in/*.3mf; do
  n=$(basename $p .3mf)
  HOME=$PWD/$O/home timeout 900 $L $p -g --output $O/$n.gcode > $O/$n.log 2>&1
  echo "$2 $n rc=$? $(wc -l < $O/$n.gcode 2>/dev/null) lines"
done

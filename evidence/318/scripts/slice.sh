#!/bin/bash
# usage: work/corpus/slice.sh <tag> [list]; slices every line of list.txt (model outname kind [args...]) into out/<tag>
T=$1
export L=$PWD/build/src/slic3r-app-launcher/slic3r-app-launcher
export HOME=$PWD/work/home-$T
export O=work/corpus/out/$T
mkdir -p $HOME $O
one() {
  m=$1; o=$2; k=$3; shift 3
  if [ "$k" = core ]; then
    set -- --printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" \
      --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" --center 125,110 "$@"
  fi
  timeout 1800 $L --export-gcode --binary-gcode=0 "$@" -o $O/$o.gcode work/corpus/models/$m > $O/$o.log 2>&1
  echo "$o exit=$?"
}
export -f one
LIST=${2:-work/corpus/list.txt}
# The first slice alone fills the fresh profile directory, then 4 in parallel.
head -n 1 $LIST | xargs -L 1 bash -c 'one "$@"' _
tail -n +2 $LIST | xargs -P 4 -L 1 bash -c 'one "$@"' _
echo "==> Done."

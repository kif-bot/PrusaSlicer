#!/bin/bash
# usage: e315/slice.sh <tag> [list]; slices every line of the list (model outname kind [args...]) into e315/out/<tag>, 4 at a time
T=$1
export L=$PWD/build/src/slic3r-app-launcher/slic3r-app-launcher
export HOME=$PWD/e315/home-$T
export O=e315/out/$T
mkdir -p $HOME $O
one() {
  m=$1; o=$2; k=$3; shift 3
  if [ "$k" = core ]; then
    set -- --printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" \
      --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" --center 125,110 "$@"
  fi
  timeout 1800 $L --export-gcode --binary-gcode=0 "$@" -o $O/$o.gcode e315/models/$m > $O/$o.log 2>&1
  echo "$o exit=$?"
}
export -f one
LIST=${2:-e315/list.txt}
head -n 1 $LIST | xargs -L 1 bash -c 'one "$@"' _
tail -n +2 $LIST | xargs -P 4 -L 1 bash -c 'one "$@"' _
echo "==> slice.sh done."

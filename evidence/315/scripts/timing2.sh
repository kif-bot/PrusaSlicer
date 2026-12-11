#!/bin/bash
# usage: e315/timing2.sh; master and head CLI interleaved in one job (same load), 5 runs each,
# then i173 sliced a second time with the head CLI (run-to-run variance of its fuzzy skin).
D=$PWD/build/src/slic3r-app-launcher
export HOME=$PWD/e315/home-timing
O=e315/timing2; mkdir -p $O $HOME
P=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" --center 125,110)
# The master CLI reproduces the base corpus.
$D/master-launcher --export-gcode --binary-gcode=0 "${P[@]}" --seam-position aligned -o $O/check_bridge_cyl_aligned.gcode e315/models/bridge_cyl.stl > $O/check.log 2>&1; echo "check rc=$?"
for spec in "bridge_grid.stl core" "tall_cup.stl core" "i166.3mf proj"; do
  set -- $spec; m=$1; k=$2
  if [ "$k" = core ]; then A=("${P[@]}"); else A=(); fi
  for mode in aligned nearest; do
    for run in 1 2 3 4 5; do
      for bin in master head; do
        L=$D/slic3r-app-launcher; [ $bin = master ] && L=$D/master-launcher
        s=$(date +%s%N)
        $L --export-gcode --binary-gcode=0 "${A[@]}" --seam-position $mode -o $O/t.gcode e315/models/$m > $O/t.log 2>&1
        rc=$?; e=$(date +%s%N)
        echo "$bin $m $mode run$run rc=$rc $(( (e - s) / 1000000 )) ms"
      done
    done
  done
done
mkdir -p e315/out/head2
for mode in aligned nearest rear random; do
  $D/slic3r-app-launcher --export-gcode --binary-gcode=0 --seam-position $mode -o e315/out/head2/i173_$mode.gcode e315/models/i173.3mf > e315/out/head2/i173_$mode.log 2>&1; echo "i173_$mode rerun rc=$?"
done
echo "==> timing2.sh done."

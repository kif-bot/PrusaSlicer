#!/bin/bash
# #284 seam corpus: slice every case with one launcher, all four seam positions. Usage: corpus.sh <launcher> <out-dir>;
# run from the source root. Each run has the 24 GB address-space limit and a timeout.
set -u
L=$1; O=$2
mkdir -p $O/g $O/l; export HOME=$PWD/$O/home; mkdir -p $HOME
: > $O/runs.jsonl
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
CORE=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4")
run() { local n=$1; shift
  python3 -B e284/scripts/bounded.py "$n" 900 24 $O/l/$n.log -- $L --no-binary-gcode --export-gcode "$@" -o $O/g/$n.gcode >> $O/runs.jsonl; }
for sp in aligned rear random nearest; do
  run mk3s-bin_s6-$sp "${MK3S[@]}" --seam-position $sp --center 125,105 e284/models/bin_s6.stl
  run mk3s-holes_16-$sp "${MK3S[@]}" --seam-position $sp --center 125,105 e284/models/holes_16.stl
  run mk3s-cell_x9-$sp "${MK3S[@]}" --seam-position $sp --duplicate 9 e284/models/cell_s24.stl
  for m in 20mm_cube A cube_with_hole cube_with_concave_hole frog_legs extruder_idler overhang V; do
    run core-$m-$sp "${CORE[@]}" --seam-position $sp tests/data/$m.obj
  done
done
run proj-seam_test_object tests/data/seam_test_object.3mf
echo "all done" >> $O/runs.jsonl

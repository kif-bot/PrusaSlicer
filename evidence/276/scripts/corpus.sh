#!/bin/bash
# #276 corpus: slice every case with one launcher. Usage: corpus.sh <launcher> <out-dir>; run from the source root.
set -u
L=$1; O=$2
mkdir -p $O/g $O/l; export HOME=$PWD/$O/home; mkdir -p $HOME
: > $O/runs.txt
run() { local n=$1; shift
  python3 -B e276/scripts/memrun.py $O/l/$n.mem 1500 -- $L --export-gcode --binary-gcode=0 "$@" --output $O/g/$n.gcode > $O/l/$n.log 2>&1
  echo "$n rc=$? $(sed -n '2,4p' $O/l/$n.mem | tr '\n' ' ')" >> $O/runs.txt; }
INDX="Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
mapfile -t AX < <(python3 -B e276/scripts/profargs.py e276/q/Prusa_XL_2T_0_4__0_4_.json "Prusa XL 2T 0.4, 0.4" 0.20mm "Prusament PLA")
mapfile -t AI < <(python3 -B e276/scripts/profargs.py e276/q/Prusa_CORE_One_INDX_8T_0.json "$INDX" "0.20mm" "Prusament PLA")
CORE=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4")
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
# 3.0 projects: painted (physical tool 2 "-2", virtual extruder "-ve") and the modifier on the same side.
for p in e276/proj/*.3mf; do n=$(basename $p .3mf); run proj-$n $p; done
# Multi-material without a virtual extruder.
run xl-two_tools "${AX[@]}" e276/models/two_tools.3mf
run xl-two_tools-wt "${AX[@]}" --wipe-tower e276/models/two_tools.3mf
run indx-five_tools "${AI[@]}" e276/models/five_tools.3mf
run indx-ranges_2 "${AI[@]}" e276/models/ranges_2.3mf
run xl-seq_two_tools "${AX[@]}" --no-wipe-tower --complete-objects e276/models/seq_two_tools.3mf
# Single material.
for m in 20mm_cube A cube_with_hole frog_legs; do run core-$m "${CORE[@]}" tests/data/$m.obj; done
run mk4-20mm_cube "${MK4[@]}" tests/data/20mm_cube.obj
run xl-box40 "${AX[@]}" e276/models/box40.stl
echo "all done" >> $O/runs.txt

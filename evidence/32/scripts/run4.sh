#!/bin/bash
# E32 triage, fourth pass on 3.0 master (53f5702a5a): #276 with 3.0 projects (physical paint and a virtual extruder),
# #277 on the INDX 8T with the wipe tower switched on (its bundle has it off).
set -u
cd "$(dirname "$0")/.."
L=build/src/slic3r-app-launcher/slic3r-app-launcher
O=e32/run4; rm -rf $O; mkdir -p $O/g $O/l $O/p; export HOME=$PWD/$O/home; mkdir -p $HOME
M=e32/models; Q=e32/run1/q
: > $O/runs.txt
run() { local n=$1; shift
  python3 -B e32/memrun.py $O/l/$n.mem 1500 -- $L --export-gcode --binary-gcode=0 "$@" --output $O/g/$n.gcode > $O/l/$n.log 2>&1
  echo "$n rc=$? $(sed -n '2,4p' $O/l/$n.mem | tr '\n' ' ')" >> $O/runs.txt; }
INDX="Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
mapfile -t AX < <(python3 -B e32/profargs.py $Q/Prusa_XL_2T_0_4__0_4_.json "Prusa XL 2T 0.4, 0.4" 0.20mm "Prusament PLA")
mapfile -t AI < <(python3 -B e32/profargs.py $Q/Prusa_CORE_One_INDX_8T*.json "$INDX" "0.20mm" "Prusament PLA")
# #276 projects.
for w in top side both; do
  $L "${AX[@]}" --export-3mf $M/painted_${w}_2.3mf --output $O/p/xl-$w-2.3mf > $O/l/exp-xl-$w.log 2>&1; echo "export xl $w rc=$?" >> $O/runs.txt
  $L "${AI[@]}" --export-3mf $M/painted_${w}_2.3mf --output $O/p/indx-$w-2.3mf > $O/l/exp-indx-$w.log 2>&1; echo "export indx $w rc=$?" >> $O/runs.txt
  python3 -B e32/mkve.py $O/p/xl-$w-2.3mf $O/p/xl-$w-ve.3mf 3 >> $O/runs.txt
  python3 -B e32/mkve.py $O/p/indx-$w-2.3mf $O/p/indx-$w-ve.3mf 9 >> $O/runs.txt
  for v in xl-$w-2 xl-$w-ve indx-$w-2 indx-$w-ve; do run 276-$v $O/p/$v.3mf; done
done
run 276-xl-unpainted "${AX[@]}" $M/box40.stl
run 276-indx-unpainted "${AI[@]}" $M/box40.stl
# #277
for n in 2 6 7 8; do
  for i in 1 2 3 4 5; do run 277-r$n-wt-$i "${AI[@]}" --wipe-tower $M/ranges_$n.3mf; [ $n = 2 ] && [ $i = 2 ] && break; done
  for i in 1 2; do run 277-r$n-nowt-$i "${AI[@]}" $M/ranges_$n.3mf; done
done
echo all done >> $O/runs.txt

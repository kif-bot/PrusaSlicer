#!/bin/bash
# #277 diagnosis, second pass (the wipe tower data is logged too, stacks at the kill): build master with a logging ConflictChecker (lines spanning more than 100000 voxels, negative
# coordinates, walk overruns; a long line is skipped), then repeat the INDX 8T + wipe tower + height range slices.
set -u
cd "$(dirname "$0")/.."
B=build; D=$B/src/slic3r-app-launcher; CC=src/libslic3r/src/libslic3r/GCode/ConflictChecker.cpp
O=e277/diag2; rm -rf $O; mkdir -p $O/l $O/g; export HOME=$PWD/$O/home; mkdir -p $HOME
cp $CC e277/ConflictChecker.master.cpp
cp e277/diag-src/ConflictChecker.cpp $CC; touch $CC
cmake --build $B -j8 --target slic3r-app-launcher > $O/build.log 2>&1; echo "build diag rc=$?" > $O/runs.txt
cp $D/slic3r-app-launcher e277/launcher.diag
cp e277/ConflictChecker.master.cpp $CC; touch $CC
L=$PWD/e277/launcher.diag; Q=e32/run1/q; M=e32/models
INDX="Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
mapfile -t AI < <(python3 -B e32/profargs.py $Q/Prusa_CORE_One_INDX_8T*.json "$INDX" "0.20mm" "Prusament PLA")
for i in $(seq 1 30); do for n in 6 7; do
  k=r$n-$i
  python3 -B e277/memrun.py $O/l/$k.mem 300 --kill-above 3000000 --stack "env LD_LIBRARY_PATH=$PWD/e32/tools $PWD/e32/tools/eu-stack" -- $L --export-gcode --binary-gcode=0 "${AI[@]}" --wipe-tower $M/ranges_$n.3mf --output $O/g/$k.gcode > $O/l/$k.log 2>&1
  echo "$k rc=$? $(sed -n '2,5p' $O/l/$k.mem | tr '\n' ' ') e277=$(grep -c E277 $O/l/$k.log)" >> $O/runs.txt
  rm -f $O/g/$k.gcode
done; done
echo all done >> $O/runs.txt

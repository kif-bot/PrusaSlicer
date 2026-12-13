#!/bin/bash
# #277 repeat rate on 3.0 master (53f5702a5a): INDX 8T, ten 2 mm height ranges, wipe tower on and off. Every run is
# killed when its resident set exceeds 4 GB, after the stacks of its threads are taken (gdb).
set -u
cd "$(dirname "$0")/.."
L=build/src/slic3r-app-launcher/slic3r-app-launcher
O=e32/run5; rm -rf $O; mkdir -p $O/g $O/l; export HOME=$PWD/$O/home; mkdir -p $HOME
M=e32/models; Q=e32/run1/q
echo "gdb: $(command -v gdb || echo missing)" > $O/runs.txt
file $L >> $O/runs.txt 2>&1
run() { local n=$1; shift
  python3 -B e32/memrun.py $O/l/$n.mem 600 --kill-above 4000000 --gdb -- $L --export-gcode --binary-gcode=0 "$@" --output $O/g/$n.gcode > $O/l/$n.log 2>&1
  echo "$n rc=$? $(sed -n '2,5p' $O/l/$n.mem | tr '\n' ' ')" >> $O/runs.txt
  rm -f $O/g/$n.gcode; }
INDX="Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
mapfile -t AI < <(python3 -B e32/profargs.py $Q/Prusa_CORE_One_INDX_8T*.json "$INDX" "0.20mm" "Prusament PLA")
for i in $(seq 1 20); do run 277-r7-wt-$i "${AI[@]}" --wipe-tower $M/ranges_7.3mf; done
for n in 2 6 8; do for i in $(seq 1 10); do run 277-r$n-wt-$i "${AI[@]}" --wipe-tower $M/ranges_$n.3mf; done; done
for n in 7 8; do for i in $(seq 1 10); do run 277-r$n-nowt-$i "${AI[@]}" $M/ranges_$n.3mf; done; done
echo all done >> $O/runs.txt

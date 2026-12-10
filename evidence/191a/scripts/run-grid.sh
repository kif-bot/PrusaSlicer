#!/bin/bash
set -u
D=build/src/slic3r-app-launcher  # base191-launcher: master library files; pr-launcher: this change
P=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --support-material everywhere --support-material-style organic)
meas() { local n=$(basename ${3%.*})-$2-$4 o=out191/grid; mkdir -p $o; export HOME=$PWD/$o/home-$n; mkdir -p $HOME
  python3 ev25/tm.py $o/$n.time $o/$n.log "$1" "${P[@]}" --export-gcode "$3" --output $o/$n.gcode
  echo "GRID $n rc=$? wall_s,maxrss_kb=$(tail -1 $o/$n.time)"; }
for r in 1 2 3; do meas $D/base191-launcher base ev25/grid/g5c.3mf $r; meas $D/pr-launcher pr ev25/grid/g5c.3mf $r; done
for r in 1 2; do for b in base pr; do L=$D/base191-launcher; [ $b = pr ] && L=$D/pr-launcher
  n=i191-$b-$r; export HOME=$PWD/out191/grid/home-$n; mkdir -p $HOME; $L --export-gcode ev25/grid/i191.3mf --output out191/grid/$n.gcode > out191/grid/$n.log 2>&1; echo "I191 $n rc=$?"; done; done
python3 ev25/runhash.py out191/grid/g5c*.gcode out191/grid/i191*.gcode 2>&1 | awk '{print $1, $NF}'
echo DONE

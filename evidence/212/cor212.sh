#!/bin/bash
# #212 corpus: usage cor212.sh <out-dir-name>, run from the workdir root.
W=$PWD; B3=$W/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
cd e23; O=$1; rm -rf $O; mkdir -p $O; export HOME=$W/e23/$O/home; mkdir -p $HOME
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
C1L=(--printer-profile "Prusa CORE One L & L+ 0.4 HF" --print-profile "0.20mm SPEED @COREONEL 0.4HF" --material-profile "Prusament PETG@COREONE HF0.4@COREONE 0.4")
s() { n=$1; shift; timeout 900 $B3 "$@" -g --output $O/$n.gcode > $O/$n.log 2>&1; echo "$n rc=$?"; }
for m in cube20 cyl6 wedge tube; do
  s mk4-$m "${MK4[@]}" m/$m.stl
  s mk4issue-$m "${MK4[@]}" --external-perimeter-speed 20 --small-perimeter-speed 45 m/$m.stl
  s c1l-$m "${C1L[@]}" m/$m.stl
done
s i212 in/i212.3mf
echo COR_DONE

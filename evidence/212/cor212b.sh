#!/bin/bash
# #212 corpus addition: the issue's speeds without the cooling slowdown, which otherwise hides the
# small perimeter speed on small layers. usage cor212b.sh <out-dir-name>
W=$PWD; B3=$W/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
cd e23; O=$1; mkdir -p $O; export HOME=$W/e23/$O/home; mkdir -p $HOME
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
s() { n=$1; shift; timeout 900 $B3 "$@" -g --output $O/$n.gcode > $O/$n.log 2>&1; echo "$n rc=$?"; }
for m in cube20 cyl6 wedge tube; do
  s mk4issue-nocool-$m "${MK4[@]}" --external-perimeter-speed 20 --small-perimeter-speed 45 --no-cooling --arc-fitting disabled m/$m.stl
  s mk4-nocool-$m "${MK4[@]}" --no-cooling --arc-fitting disabled m/$m.stl
done
echo COR_DONE

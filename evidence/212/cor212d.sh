#!/bin/bash
# #212 corpus addition: bundled presets whose small perimeter speed is above a perimeter role speed
# (CORE One L: BALANCED perimeter 150 < small 170, DRAFT external 180 < small 200).
W=$PWD; B3=$W/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
cd e23; O=$1; mkdir -p $O; export HOME=$W/e23/$O/home; mkdir -p $HOME
s() { n=$1; shift; timeout 900 $B3 "$@" -g --output $O/$n.gcode > $O/$n.log 2>&1; echo "$n rc=$?"; [ -s $O/$n.gcode ] || tail -3 $O/$n.log; }
C1LP="Prusament PETG@COREONE HF0.4@COREONE 0.4"
for m in cube20 cyl6 wedge tube; do
  for v in "" "--no-cooling"; do t=${v:+-nocool}
    s c1lbal$t-$m --printer-profile "Prusa CORE One L & L+ 0.4 HF" --print-profile "0.20mm BALANCED @COREONEL 0.4HF" --material-profile "$C1LP" --arc-fitting disabled $v m/$m.stl
    s c1ldraft$t-$m --printer-profile "Prusa CORE One L & L+ 0.4 HF" --print-profile "0.28mm DRAFT @COREONEL 0.4HF" --material-profile "$C1LP" --arc-fitting disabled $v m/$m.stl
  done
done
echo COR_DONE

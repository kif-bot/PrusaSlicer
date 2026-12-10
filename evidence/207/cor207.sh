#!/bin/bash
# #207 corpus: usage cor207.sh <out-dir-name>, run from the workdir root.
W=$PWD; B3=$W/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
cd e23; O=$1; rm -rf $O; mkdir -p $O; export HOME=$W/e23/$O/home; mkdir -p $HOME
P=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4")
for mat in "Prusament PLA @MK4 0.4|pla" "Prusament PETG V0@MK4 0.4|v0" "Prusament PETG Magnetite 40%@MK4 0.4|mag" "Prusament TPU 95A@MK4 0.4|tpu"; do
  M=${mat%|*}; t=${mat#*|}
  for m in cube20 cyl6 wedge tube; do
    timeout 900 $B3 "${P[@]}" --material-profile "$M" m/$m.stl -g --output $O/$t-$m.gcode > $O/$t-$m.log 2>&1; echo "$t-$m rc=$?"
    timeout 900 $B3 "${P[@]}" --material-profile "$M" --arc-fitting disabled m/$m.stl -g --output $O/$t-$m-noarc.gcode > $O/$t-$m-noarc.log 2>&1; echo "$t-$m-noarc rc=$?"
  done
done
echo COR_DONE

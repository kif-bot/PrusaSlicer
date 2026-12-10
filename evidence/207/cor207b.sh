#!/bin/bash
# #207 corpus addition: an extrusion multiplier below 1, and runs without the cooling slowdown so
# that each move pairs exactly. usage cor207b.sh <out-dir-name>
W=$PWD; B3=$W/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
cd e23; O=$1; mkdir -p $O; rm -f $O/vstpu-*; export HOME=$W/e23/$O/home; mkdir -p $HOME
P=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4")
run() { t=$1; shift; timeout 900 $B3 "${P[@]}" "$@" m/$m.stl -g --output $O/$t-$m.gcode > $O/$t-$m.log 2>&1; echo "$t-$m rc=$?"; }
for m in cube20 cyl6 wedge tube; do
  run em085 --material-profile "Prusament PLA @MK4 0.4" --extrusion-multiplier 0.85
  run em085-noarc --material-profile "Prusament PLA @MK4 0.4" --extrusion-multiplier 0.85 --arc-fitting disabled
  run em085-nocool --material-profile "Prusament PLA @MK4 0.4" --extrusion-multiplier 0.85 --arc-fitting disabled --no-cooling
  run v0-nocool --material-profile "Prusament PETG V0@MK4 0.4" --arc-fitting disabled --no-cooling
  run mag-nocool --material-profile "Prusament PETG Magnetite 40%@MK4 0.4" --arc-fitting disabled --no-cooling
done
grep -m4 -E "^; (extrusion_multiplier|filament_max_volumetric_speed|cooling|filament_settings_id) =" $O/em085-nocool-cube20.gcode
echo COR_DONE

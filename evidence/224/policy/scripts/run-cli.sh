#!/bin/bash
# Usage: run-cli.sh BUILD_DIR OUT_DIR
# Slices a 20 mm cube with the MK4S 0.4 HF profiles (0.4 mm nozzle) at layer heights and extrusion
# widths out of the usual range for the nozzle.
B="$1"; O="$2"; mkdir -p "$O"
CLI="$B/src/slic3r-app-launcher/slic3r-app-launcher"
H=$(mktemp -d); export HOME="$H"
P=(--printer-profile "Prusa MK4S 0.4 HF" --print-profile "0.20mm SPEED @MK4S 0.4HF" --material-profile "Prusament PLA @MK4S HF0.4@MK4S 0.4")
W07=(--extrusion-width 0.7 --perimeter-extrusion-width 0.7 --external-perimeter-extrusion-width 0.7
     --infill-extrusion-width 0.7 --solid-infill-extrusion-width 0.7 --top-infill-extrusion-width 0.7 --support-material-extrusion-width 0.7)
W08=(--extrusion-width 0.8 --perimeter-extrusion-width 0.8 --external-perimeter-extrusion-width 0.8
     --infill-extrusion-width 0.8 --solid-infill-extrusion-width 0.8 --top-infill-extrusion-width 0.8 --support-material-extrusion-width 0.8)
WAUTO=(--extrusion-width 0 --perimeter-extrusion-width 0 --external-perimeter-extrusion-width 0
       --infill-extrusion-width 0 --solid-infill-extrusion-width 0 --top-infill-extrusion-width 0 --support-material-extrusion-width 0)
run() { # name, options...
  local name="$1"; shift
  echo "\$ prusa-slicer --export-gcode <MK4S 0.4 profiles> $* cube20.stl" > "$O/$name.txt"
  "$CLI" --export-gcode "${P[@]}" "$@" \
    --output "$H/$name.gcode" "$(dirname "$0")/cube20.stl" >> "$O/$name.raw" 2>&1
  echo "exit code: $?" >> "$O/$name.exit"
  # Drop the D-Bus and bed model noise of a headless run and the local paths of the log.
  grep -vE "DBus|Dbus|bed model|stl_open_count_facets" "$O/$name.raw" \
    | sed -E 's#/[^ ]*/##g; s#^\[[^]]*\] ##' | head -30 >> "$O/$name.txt"
  cat "$O/$name.exit" >> "$O/$name.txt"; rm -f "$O/$name.raw" "$O/$name.exit"
  if [ -f "$H/$name.gcode" ]; then
    { echo "G-code written: $(grep -c '^G1' "$H/$name.gcode") G1 lines, $(grep -c '^;LAYER_CHANGE' "$H/$name.gcode") layers";
      grep -E "^; (layer_height|first_layer_height|perimeter_extrusion_width|extrusion_width) =" "$H/$name.gcode"; } >> "$O/$name.txt"
  else
    echo "No G-code written." >> "$O/$name.txt"
  fi
}
run 1-layer-0.5-widths-0.7    --layer-height 0.5 "${W07[@]}"
run 2-layer-0.5-profile-widths --layer-height 0.5
run 3-layer-0.5-auto-widths   --layer-height 0.5 "${WAUTO[@]}"
run 4-layer-0.7-widths-0.8    --layer-height 0.7 "${W08[@]}"
run 5-first-layer-0.5         --first-layer-height 0.5 --first-layer-extrusion-width 0.7
run 6-perimeter-width-1.4     --perimeter-extrusion-width 1.4
rm -rf "$H"

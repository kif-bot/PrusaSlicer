#!/bin/bash
# Usage: run-cli.sh BUILD_DIR OUT_DIR
# A 20 mm cube with the MK4S 0.4 HF profiles (0.4 mm nozzle).
B="$1"; O="$2"; mkdir -p "$O"
CLI="$B/src/slic3r-app-launcher/slic3r-app-launcher"
H=$(mktemp -d); export HOME="$H"
P=(--printer-profile "Prusa MK4S 0.4 HF" --print-profile "0.20mm SPEED @MK4S 0.4HF" --material-profile "Prusament PLA @MK4S HF0.4@MK4S 0.4")
W08=(--extrusion-width 0.8 --perimeter-extrusion-width 0.8 --external-perimeter-extrusion-width 0.8
     --infill-extrusion-width 0.8 --solid-infill-extrusion-width 0.8 --top-infill-extrusion-width 0.8
     --support-material-extrusion-width 0.8)
WAUTO=(--extrusion-width 0 --perimeter-extrusion-width 0 --external-perimeter-extrusion-width 0
       --infill-extrusion-width 0 --solid-infill-extrusion-width 0 --top-infill-extrusion-width 0
       --support-material-extrusion-width 0)
run() { # name, options...
  local name="$1"; shift
  echo "\$ prusa-slicer --export-gcode <MK4S 0.4 profiles> $* cube20.stl" > "$O/$name.txt"
  "$CLI" --export-gcode "${P[@]}" "$@" \
    --output "$H/$name.gcode" "$(dirname "$0")/cube20.stl" >> "$O/$name.raw" 2>&1
  echo "exit code: $?" >> "$O/$name.exit"
  grep -vE "DBus|Dbus|bed model|stl_open_count_facets" "$O/$name.raw" \
    | sed -E 's#/[^ ]*/##g; s#^\[[^]]*\] ##' | head -30 >> "$O/$name.txt"
  cat "$O/$name.exit" >> "$O/$name.txt"; rm -f "$O/$name.raw" "$O/$name.exit"
  if [ -f "$H/$name.gcode" ]; then
    echo "G-code written: $(grep -c '^G1' "$H/$name.gcode") G1 lines, $(grep -c '^;LAYER_CHANGE' "$H/$name.gcode") layers" >> "$O/$name.txt"
  else
    echo "No G-code written." >> "$O/$name.txt"
  fi
}
run 1-first-layer-width-4.4  --first-layer-extrusion-width 4.4
run 2-layer-0.44-auto-widths --layer-height 0.44 "${WAUTO[@]}"
run 3-perimeter-width-1.4    --perimeter-extrusion-width 1.4
run 4-layer-0.7-widths-0.8   --layer-height 0.7 "${W08[@]}"
rm -rf "$H"

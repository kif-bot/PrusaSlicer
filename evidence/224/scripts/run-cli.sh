#!/bin/bash
# Usage: run-cli.sh BUILD_DIR OUT_DIR
# Slices a 20 mm cube with the MK4S 0.4 HF profiles and a 0.3 mm layer height, with width values
# not above the layer height for a feature that is not printed.
B="$1"; O="$2"; mkdir -p "$O"
CLI="$B/src/slic3r-app-launcher/slic3r-app-launcher"
H=$(mktemp -d); export HOME="$H"
P=(--printer-profile "Prusa MK4S 0.4 HF" --print-profile "0.20mm SPEED @MK4S 0.4HF" --material-profile "Prusament PLA @MK4S HF0.4@MK4S 0.4")
run() { # name, options...
  local name="$1"; shift
  echo "\$ prusa-slicer --export-gcode <profiles> --layer-height 0.3 --first-layer-height 0.3 $* cube20.stl" > "$O/$name.txt"
  "$CLI" --export-gcode "${P[@]}" --layer-height 0.3 --first-layer-height 0.3 "$@" \
    --output "$H/$name.gcode" "$(dirname "$0")/cube20.stl" >> "$O/$name.raw" 2>&1
  echo "exit code: $?" >> "$O/$name.exit"
  # Drop the D-Bus and bed model noise of a headless run and the local paths of the log.
  grep -vE "DBus|Dbus|bed model|stl_open_count_facets" "$O/$name.raw" \
    | sed -E 's#/[^ ]*/##g; s#^\[[^]]*\] ##' | head -20 >> "$O/$name.txt"
  cat "$O/$name.exit" >> "$O/$name.txt"; rm -f "$O/$name.raw" "$O/$name.exit"
  if [ -f "$H/$name.gcode" ]; then
    { echo "G-code header widths:"; grep -E "^; (top )?infill extrusion width" "$H/$name.gcode";
      echo "lines with ;TYPE:Top solid infill: $(grep -c '^;TYPE:Top solid infill' "$H/$name.gcode")";
      echo "lines with ;TYPE:Internal infill: $(grep -c '^;TYPE:Internal infill' "$H/$name.gcode")"; } >> "$O/$name.txt"
  fi
}
run 1-top-off  --top-solid-layers 0 --top-solid-min-thickness 0 --top-infill-extrusion-width 0.3
run 2-top-on   --top-solid-layers 4 --top-solid-min-thickness 0 --top-infill-extrusion-width 0.3
run 3-sparse-off --fill-density 0% --infill-extrusion-width 0.3
run 4-sparse-on  --fill-density 15% --infill-extrusion-width 0.3
rm -rf "$H"

#!/usr/bin/env bash
# usage: corpus.sh <build-dir> <out-dir>; slices the E14 corpus for a before/after G-code diff.
set -u
B=$1/src/slic3r-app-launcher/slic3r-app-launcher; OUT=$2; IN=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"; export HOME=$PWD/$OUT/home; mkdir -p "$HOME"
P=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4" --no-wipe-tower)
run() { n=$1; shift; "$B" "$@" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1; echo "== $n rc=$?"; }
for m in acp126 bottle130; do
  run $m-xl "${P[@]}" --export-gcode "$IN/$m.stl"
  run $m-xl-wipe0-extra "${P[@]}" --wipe --retract-before-wipe 0% --retract-restart-extra 0.2 --export-gcode "$IN/$m.stl"
  run $m-xl-wipe50-extra "${P[@]}" --wipe --retract-before-wipe 50% --retract-restart-extra 0.2 --export-gcode "$IN/$m.stl"
  run $m-xl-twotools-extra "${P[@]}" --wipe --retract-before-wipe 0% --retract-restart-extra 0.2 --retract-restart-extra-toolchange 0.3 --infill-extruder 2 --export-gcode "$IN/$m.stl"
done
run holder128 --export-gcode "$IN/holder128.3mf"
run vase-len --load "$IN/vase-len.json" --export-gcode "$IN/bottle130.stl"

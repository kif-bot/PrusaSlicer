#!/usr/bin/env bash
# usage: slice.sh <build-dir> <out-dir>; slices the reporters' models of E14 with their key options.
set -u
B=$1/src/slic3r-app-launcher/slic3r-app-launcher; OUT=$2; IN=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"; export HOME=$PWD/$OUT/home; mkdir -p "$HOME"
P=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4" --no-wipe-tower)
run() { n=$1; shift; "$B" "${P[@]}" "$@" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1; echo "== $n rc=$?"; }
runl() { n=$1; shift; "$B" "$@" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1; echo "== $n rc=$?"; }
# 126: the reporter's retraction options
R=(--retract-before-travel 0 --retract-length 2 --retract-lift 1 --fill-density 20% --no-wipe)
run acp126 "${R[@]}" --avoid-crossing-perimeters --only-retract-when-crossing-perimeters --export-gcode "$IN/acp126.stl"
run acp126-no-orwcp "${R[@]}" --avoid-crossing-perimeters --no-only-retract-when-crossing-perimeters --export-gcode "$IN/acp126.stl"
run acp126-no-acp "${R[@]}" --no-avoid-crossing-perimeters --only-retract-when-crossing-perimeters --export-gcode "$IN/acp126.stl"
# 130: spiral vase with firmware retraction, and with a retraction length
runl bottle130-fw --load "$IN/vase-fw.json" --export-gcode "$IN/bottle130.stl"
runl bottle130-len --load "$IN/vase-len.json" --export-gcode "$IN/bottle130.stl"

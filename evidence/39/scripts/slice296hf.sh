#!/bin/bash
# usage: slice296.sh <model> <outname> [extra args...]
SP=$(cd "$(dirname "$0")/.." && pwd)
m=$1; o=$2; shift 2
timeout 900 "$SP/tools/ps296.sh" --printer-profile "Prusa CORE One HF0.4 nozzle" --print-profile "0.20mm SPEED @COREONE HF0.4" --material-profile "Prusament PLA @COREONE HF0.4" --export-gcode --binary-gcode=0 --center 125,110 "$@" -o "$SP/out/296hf/$o.gcode" "$SP/models/$m" > "$SP/out/296hf/$o.log" 2>&1
echo "$o exit=$?"

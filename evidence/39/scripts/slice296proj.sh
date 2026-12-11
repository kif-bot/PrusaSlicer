#!/bin/bash
# usage: slice296proj.sh <height> <tag> [extra...]; slices the local project variant with the 2.9.6 BALANCED HF profile
SP=$(cd "$(dirname "$0")/.." && pwd); h=$1; t=$2; shift 2
timeout 900 "$SP/tools/ps296.sh" --printer-profile "Prusa CORE One HF0.4 nozzle" --print-profile "0.20mm BALANCED @COREONE HF0.4" --material-profile "Prusament PLA @COREONE HF0.4" --export-gcode --binary-gcode=0 "$@" -o "$SP/out/296proj/${t}_h$h.gcode" "$SP/derived317/lidbox_rep_h$h.3mf" > "$SP/out/296proj/${t}_h$h.log" 2>&1
echo "${t}_h$h exit=$?"

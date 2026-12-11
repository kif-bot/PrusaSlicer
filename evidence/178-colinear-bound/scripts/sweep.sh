#!/bin/bash
# Slice the arc bars of models879/ (written by gen_arcs.py) with Arachne, and three of them with Classic.
# Usage: sweep.sh <launcher binary> <out dir> ; run from the directory holding models879/
L="$1"; OUT="$2"; mkdir -p "$OUT"
PROF=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
slice() { local o=$1 m=$2; shift 2
  "$L" "${PROF[@]}" "$@" --arc-fitting disabled --skirts 0 --center 125,105 --no-binary-gcode -g -o "$o" "$m" > "$o.log" 2>&1 || echo "FAILED $o"; }
for m in models879/arcbar_R*.stl; do b=$(basename "$m" .stl); slice "$OUT/${b}_arachne.gcode" "$m" --perimeter-generator arachne; done
for R in 1875 4000 10000; do slice "$OUT/arcbar_R${R}_classic.gcode" "models879/arcbar_R$R.stl" --perimeter-generator classic; done

#!/usr/bin/env bash
# usage: corpus.sh <build-dir> <out-dir>: slices every model in ev15/m with its own configuration, or with the XL set if that fails.
B=$1/src/slic3r-app-launcher/slic3r-app-launcher; OUT=$2
mkdir -p "$OUT"; export HOME=$PWD/$OUT/home; mkdir -p "$HOME"; export B OUT
one() { m=$1; n=$(basename "${m%.*}")
  P=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4" --no-wipe-tower --skirts 0)
  if [ "${m##*.}" = 3mf ] && "$B" --export-gcode "$m" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1; then echo "== $n own"; return; fi
  "$B" "${P[@]}" --export-gcode "$m" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1; echo "== $n xl rc=$?"; }
export -f one
ls ev15/m/* | xargs -d '\n' -P 6 -I{} bash -c 'one "{}"'

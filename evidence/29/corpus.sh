#!/usr/bin/env bash
# usage: pa.sh <build-dir> <out-dir>; slices a 2-tool cube with every flavour and PA mode,
# then lists the pressure advance and tool change lines of each G-code.
set -u
B=$1/src/slic3r-app-launcher/slic3r-app-launcher; OUT=$2
mkdir -p "$OUT"; export HOME=$PWD/$OUT/home; mkdir -p "$HOME"
python3 - "$OUT/cube.stl" <<'PY'
import sys
s=20.0
v=[(x,y,z) for x in (0,s) for y in (0,s) for z in (0,s)]
f=[(0,2,3,1),(4,5,7,6),(0,1,5,4),(2,6,7,3),(0,4,6,2),(1,3,7,5)]
with open(sys.argv[1],'w') as o:
    o.write('solid c\n')
    for a,b,c,d in f:
        for t in ((a,b,c),(a,c,d)):
            o.write(' facet normal 0 0 0\n  outer loop\n')
            for i in t: o.write('   vertex %g %g %g\n'%v[i])
            o.write('  endloop\n endfacet\n')
    o.write('endsolid c\n')
PY
for fl in ${FLAVOURS:-klipper marlin2 marlin reprapfirmware prusabuddy}; do
  for pa in disabled enabled; do
    for ram in ${RAMMING:-no-ramming ramming}; do
      n=$fl-$pa-$ram
      extra="--filament-multitool-ramming 0,0"; [ $ram = ramming ] && extra="--filament-multitool-ramming 1,1"
      $B --printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4" --gcode-flavor $fl --machine-limits-usage time_estimate_only \
         --pressure-advance $pa --pressure-advance-value 0.05 $extra \
         --perimeter-extruder 1 --infill-extruder 2 --solid-infill-extruder 2 --wipe-tower \
         --export-gcode "$OUT/cube.stl" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1
      echo "== $n rc=$?"
      grep -n -E '^(M900|M572|SET_PRESSURE_ADVANCE|T[0-9])|CP TOOLCHANGE (UNLOAD|START)' "$OUT/$n.gcode" | head -16
    done
  done
done

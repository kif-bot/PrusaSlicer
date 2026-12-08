#!/usr/bin/env bash
# usage: corpus.sh <build-dir> <out-dir>
# Slices a 20 mm cube on the Prusa XL 2T (both tools, the first tool only, with and without a
# wipe tower) and on the Prusa MK4 (one extruder). Exits non-zero if a slice fails.
set -u
B=$1/src/slic3r-app-launcher/slic3r-app-launcher; OUT=$2
rm -rf "$OUT"; mkdir -p "$OUT"; export HOME=$PWD/$OUT/home; mkdir -p "$HOME"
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
XL=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4")
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
FAILED=0
run() { local n=$1; shift; "$B" "$@" --export-gcode "$OUT/cube.stl" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1; local rc=$?
  echo "== $n rc=$rc"; [ $rc = 0 ] || FAILED=1; }
run xl2t-both "${XL[@]}" --no-wipe-tower --infill-extruder 2 --solid-infill-extruder 2
run xl2t-both-tower "${XL[@]}" --wipe-tower --infill-extruder 2 --solid-infill-extruder 2
run xl2t-first "${XL[@]}" --no-wipe-tower
run xl2t-first-toolchange20 "${XL[@]}" --no-wipe-tower --retract-length-toolchange 20
run mk4 "${MK4[@]}"
exit $FAILED

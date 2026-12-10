#!/usr/bin/env bash
# usage: corpus.sh <build-dir> <out-dir>
# Slices a 20 mm cube on the Prusa XL 2T (both tools, the first tool only, with and without a
# wipe tower) and on the Prusa MK4 (one extruder). The output directory must not exist. Exits
# non-zero if a slice fails.
set -u
[ $# = 2 ] || { echo "usage: $0 <build-dir> <out-dir>" >&2; exit 2; }
[ -e "$2" ] && { echo "$2 exists, give a new directory" >&2; exit 2; }
mkdir -p "$2" || exit 2
B=$(realpath "$1")/src/slic3r-app-launcher/slic3r-app-launcher; OUT=$(realpath "$2")
# A fresh profile directory, the user's settings do not change the output.
export HOME=$OUT/home; mkdir "$HOME"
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
run mk4 "${MK4[@]}"
MK4FW=("${MK4[@]}" --use-firmware-retraction)
run mk4-fw "${MK4FW[@]}"
run mk4-fw-abs "${MK4FW[@]}" --no-use-relative-e-distances --before-layer-gcode ""
run mk4-fw-abs-extra "${MK4FW[@]}" --no-use-relative-e-distances --before-layer-gcode "" --retract-restart-extra -1
exit $FAILED

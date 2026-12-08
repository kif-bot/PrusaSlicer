#!/usr/bin/env bash
# usage: corpus.sh <build-dir> <out-dir> <input-dir>
# Slices a cube, the model of #126 and the project of #128 on the XL profile (as the E14 corpus of
# evidence/127) with wipe and avoid crossing perimeters on and off. Exits non-zero if a slice fails.
# <input-dir> holds:
#   acp126.stl     the model attached to #126, converted from its 3MF with evidence/126/tostl.py
#   holder128.3mf  the project attached to #128, as the reporter attached it
set -u
B=$1/src/slic3r-app-launcher/slic3r-app-launcher; OUT=$2; IN=$(cd "$3" && pwd)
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
P=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4" --no-wipe-tower)
FAILED=0
run() { local n=$1; shift; "$B" "$@" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1; local rc=$?
  echo "== $n rc=$rc"; [ $rc = 0 ] || FAILED=1; }
for m in cube:"$OUT/cube.stl" acp126:"$IN/acp126.stl"; do
  n=${m%%:*}; f=${m#*:}
  run $n-profile "${P[@]}" --export-gcode "$f"
  run $n-wipe-avoid "${P[@]}" --wipe --avoid-crossing-perimeters --export-gcode "$f"
  run $n-wipe-noavoid "${P[@]}" --wipe --no-avoid-crossing-perimeters --export-gcode "$f"
  run $n-nowipe-avoid "${P[@]}" --no-wipe --avoid-crossing-perimeters --export-gcode "$f"
done
run holder128 --export-gcode "$IN/holder128.3mf"
run holder128-wipe-avoid --wipe --avoid-crossing-perimeters --export-gcode "$IN/holder128.3mf"
exit $FAILED

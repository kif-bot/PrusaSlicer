#!/bin/bash
# Usage: make_project.sh <launcher binary> <output 3MF> <variant: tall|short|multi>. Two boxes on a
# CORE One with complete_objects, in this model order, at the positions of their meshes
# (--dont-arrange), saved as a project.
#   tall:  T 30x30x150 mm at X 95..125, Y 120..150, then S 20x20x10 mm at X 160..180, Y 40..60.
#   short: A 30x30x15 mm at the place of T, then B 20x20x10 mm at the place of S.
#   multi: three boxes 30x30x150 mm at X 30..60, 95..125 and 160..190, Y 120..150, then S.
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
OUT3MF="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
VARIANT=$3
WORK=$(mktemp -d); export HOME=$WORK/home; mkdir -p "$HOME"
cd "$WORK"
python3 - "$VARIANT" <<'PY'
import sys
def box(name, x0, y0, sx, sy, sz):
    v = [(x0, y0, 0), (x0 + sx, y0, 0), (x0 + sx, y0 + sy, 0), (x0, y0 + sy, 0),
         (x0, y0, sz), (x0 + sx, y0, sz), (x0 + sx, y0 + sy, sz), (x0, y0 + sy, sz)]
    f = [(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
    with open(name, "w") as o:
        o.write("solid box\n")
        for a, b, c in f:
            o.write(" facet normal 0 0 0\n  outer loop\n")
            for i in (a, b, c):
                o.write("   vertex %g %g %g\n" % v[i])
            o.write("  endloop\n endfacet\n")
        o.write("endsolid box\n")
if sys.argv[1] == "multi":
    box("1.stl", 30, 120, 30, 30, 150)
    box("2.stl", 95, 120, 30, 30, 150)
    box("3.stl", 160, 120, 30, 30, 150)
    box("4.stl", 160, 40, 20, 20, 10)
else:
    first_height = 150 if sys.argv[1] == "tall" else 15
    box("1.stl", 95, 120, 30, 30, first_height)
    box("2.stl", 160, 40, 20, 20, 10)
PY
"$BIN" --printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm BALANCED @COREONE 0.4HF" \
    --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" --complete-objects --dont-arrange --merge \
    --export-3mf -o "$OUT3MF" $(ls [0-9].stl) > log.txt 2>&1
echo "make_project exit code: $?"
grep -v "^\[" log.txt | sed "s|$WORK/||g"
rm -rf "$WORK"

#!/bin/bash
# Usage: make_project.sh <launcher binary> <output 3MF>. Three boxes on a CORE One with
# complete_objects, arranged by the CLI (sequential arrange), saved as a project.
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
OUT3MF="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
WORK=$(mktemp -d); export HOME=$WORK/home; mkdir -p "$HOME"
cd "$WORK"
python3 - <<'PY'
def box(name, sx, sy, sz):
    v = [(0, 0, 0), (sx, 0, 0), (sx, sy, 0), (0, sy, 0),
         (0, 0, sz), (sx, 0, sz), (sx, sy, sz), (0, sy, sz)]
    f = [(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
    with open(name, "w") as o:
        o.write("solid box\n")
        for a, b, c in f:
            o.write(" facet normal 0 0 0\n  outer loop\n")
            for i in (a, b, c):
                o.write("   vertex %g %g %g\n" % v[i])
            o.write("  endloop\n endfacet\n")
        o.write("endsolid box\n")
box("A.stl", 40, 30, 15)
box("B.stl", 25, 25, 40)
box("C.stl", 30, 20, 10)
PY
"$BIN" --printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm BALANCED @COREONE 0.4HF" \
    --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" --complete-objects --merge \
    --export-3mf -o "$OUT3MF" A.stl B.stl C.stl > log.txt 2>&1
echo "make_project exit code: $?"
grep -v "^\[" log.txt | sed "s|$WORK/||g"
rm -rf "$WORK"

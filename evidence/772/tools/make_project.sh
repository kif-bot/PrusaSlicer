#!/bin/bash
# Usage: make_project.sh <launcher binary> <output 3MF> <variant: tall|short>. Two boxes on an
# Original Prusa MK2.5S (no gantry model: the collision check uses its generic model with
# extruder_clearance_radius and extruder_clearance_height) with complete_objects, in this model
# order, at the positions of their meshes (--dont-arrange), saved as a project.
#   tall:  T 30x30x60 mm at X 95..125, Y 120..150, then S 20x20x10 mm at X 160..180, Y 40..60.
#   short: A 30x30x15 mm at the place of T, then B 20x20x10 mm at the place of S.
#   inband: T, then S at X 190..210, Y 95..115 mm.
# Then the same CLI slices the project with --fail-on-sequential-collision.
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
first_height = 15 if sys.argv[1] == "short" else 60
box("1.stl", 95, 120, 30, 30, first_height)
if sys.argv[1] == "inband":
    box("2.stl", 190, 95, 20, 20, 10)
else:
    box("2.stl", 160, 40, 20, 20, 10)
PY
PROFILES=(--printer-profile "Prusa MK2.5S 0.4" --print-profile "0.20mm NORMAL @MK2.5 0.4"
    --material-profile "Prusament PLA @MK2.5_MK3 0.4")
"$BIN" "${PROFILES[@]}" --complete-objects --dont-arrange --merge \
    --export-3mf -o "$OUT3MF" $(ls [0-9].stl) > log.txt 2>&1
echo "make_project exit code: $?"
grep -v "^\[" log.txt | sed "s|$WORK/||g"
"$BIN" "${PROFILES[@]}" --complete-objects --dont-arrange --merge --fail-on-sequential-collision \
    --export-gcode -o "$WORK/out.gcode" $(ls [0-9].stl) > log.txt 2>&1
echo "slice exit code: $?"
grep -E "^; *extruder_clearance_(height|radius)" "$WORK/out.gcode" 2>/dev/null
grep -v "^\[" log.txt | sed "s|$WORK/||g"
rm -rf "$WORK"

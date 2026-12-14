#!/bin/bash
# Usage: make_project.sh <launcher binary> <output 3MF> <variant>. Three objects on an Original
# Prusa MK2.5S (no gantry model: the collision check uses its generic model with
# extruder_clearance_radius) with complete_objects, in this model order, at the positions of their
# meshes (--dont-arrange), saved as a project. All are 10 mm tall.
#   1.stl: a 20 x 20 mm box at X 50..70, Y 110..130 mm
#   2.stl: a cylinder of 20 mm (64 sides) at X 150..170, Y 110..130 mm
#   3.stl: a 10 x 10 mm box at X 105..115, Y 40..50 mm (variant "plain"), or at X 86..96,
#          Y 146..156 mm, inside the corner of the zone of the check of the box but outside
#          its round outline (variant "corner": the CLI must report the collision).
# Then the same CLI slices the project with --fail-on-sequential-collision.
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
OUT3MF="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
VARIANT=$3
WORK=$(mktemp -d); export HOME=$WORK/home; mkdir -p "$HOME"
cd "$WORK"
python3 -B - "$VARIANT" <<'PY'
import sys, math
def write(name, v, f):
    with open(name, "w") as o:
        o.write("solid s\n")
        for a, b, c in f:
            o.write(" facet normal 0 0 0\n  outer loop\n")
            for i in (a, b, c):
                o.write("   vertex %.6f %.6f %.6f\n" % v[i])
            o.write("  endloop\n endfacet\n")
        o.write("endsolid s\n")
def prism(name, pts, h):
    n = len(pts)
    v = [(x, y, 0) for x, y in pts] + [(x, y, h) for x, y in pts]
    f = [(0, i + 1, i) for i in range(1, n - 1)] + [(n, n + i, n + i + 1) for i in range(1, n - 1)]
    for i in range(n):
        j = (i + 1) % n
        f += [(i, j, n + j), (i, n + j, n + i)]
    write(name, v, f)
def box(name, x0, y0, sx, sy, h):
    prism(name, [(x0, y0), (x0 + sx, y0), (x0 + sx, y0 + sy), (x0, y0 + sy)], h)
box("1.stl", 50, 110, 20, 20, 10)
prism("2.stl", [(160 + 10 * math.cos(2 * math.pi * i / 64), 120 + 10 * math.sin(2 * math.pi * i / 64)) for i in range(64)], 10)
if sys.argv[1] == "corner":
    box("3.stl", 86, 146, 10, 10, 10)
else:
    box("3.stl", 105, 40, 10, 10, 10)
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

#!/bin/bash
# Usage: transcript.sh <launcher binary>. Prints a CLI transcript of sequential prints.
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
WORK=$(mktemp -d); export HOME=$WORK/home; mkdir -p "$HOME"
cd "$WORK"
python3 - <<'PY'
def box(name, x0, y0, sx, sy, sz):
    v = [(x0, y0, 0), (x0+sx, y0, 0), (x0+sx, y0+sy, 0), (x0, y0+sy, 0),
         (x0, y0, sz), (x0+sx, y0, sz), (x0+sx, y0+sy, sz), (x0, y0+sy, sz)]
    f = [(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
    with open(name, "w") as o:
        o.write("solid box\n")
        for a, b, c in f:
            o.write(" facet normal 0 0 0\n  outer loop\n")
            for i in (a, b, c):
                o.write("   vertex %g %g %g\n" % v[i])
            o.write("  endloop\n endfacet\n")
        o.write("endsolid box\n")
# Two 20 x 20 x 10 mm boxes 1 mm apart in X.
box("left.stl", 50, 50, 20, 20, 10)
box("right.stl", 71, 50, 20, 20, 10)
# A 40 mm tall box and a 5 mm low box 140 mm apart in X. The tall box is 10 to 30 mm behind
# the low one, where the X axis of the MK3 is while the low box is printed.
box("tall.stl", 20, 130, 20, 20, 40)
box("low.stl", 180, 100, 20, 20, 5)
# Two 20 x 20 x 10 mm boxes 100 mm apart.
box("far1.stl", 30, 30, 20, 20, 10)
box("far2.stl", 150, 150, 20, 20, 10)
PY
PROFILES=(--printer-profile "Prusa MK3 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Prusament PLA @MK2.5_MK3 0.4")
run() {
    echo "\$ prusa-slicer <MK3 profiles> --complete-objects --merge --dont-arrange --export-gcode -o out/print.gcode $*"
    rm -rf out; mkdir out
    "$BIN" "${PROFILES[@]}" --complete-objects --merge --dont-arrange --export-gcode -o out/print.gcode --loglevel 1 "$@" > log.txt 2>&1
    code=$?
    grep -v "^\[" log.txt | sed "s|$WORK/||g"
    echo "exit code: $code"
    echo "files in out/: $(ls out | tr '\n' ' ')"
    echo
}
echo "# Boxes 1 mm apart: the nozzle hits the left box while the right one is printed."
run left.stl right.stl
run --fail-on-sequential-collision left.stl right.stl
echo "# A tall box printed first: the X axis hits it while the low box is printed."
run tall.stl low.stl
echo "# The same boxes, the low one first."
run low.stl tall.stl
echo "# Boxes far apart."
run --fail-on-sequential-collision far1.stl far2.stl
echo "\$ prusa-slicer --help | grep -A3 -- --fail-on-sequential-collision"
"$BIN" --help 2>&1 | grep -A3 -- '--fail-on-sequential-collision'
echo
rm -rf "$WORK"

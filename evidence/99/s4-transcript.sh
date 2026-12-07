#!/bin/bash
# Usage: transcript.sh <launcher binary>. Prints a CLI transcript of a sequential print arranged
# with --complete-objects (the default arrange of the CLI, no --dont-arrange).
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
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
# A 180 mm tall box, given first, and a 5 mm low box. The extruder model of the Core One has a
# box over the whole bed above 170 mm: the tall box can only be printed last.
box("tall.stl", 20, 20, 180)
box("low.stl", 20, 20, 5)
# A bar longer than both sides of the 250 x 220 mm bed; it fits only turned diagonally.
box("bar.stl", 290, 5, 2)
PY
PROFILES=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm BALANCED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4")
run() {
    echo "\$ prusa-slicer <CORE One profiles> --complete-objects --gcode-label-objects octoprint --merge --export-gcode -o out/print.gcode $*"
    rm -rf out; mkdir out
    "$BIN" "${PROFILES[@]}" --complete-objects --gcode-label-objects octoprint --merge --export-gcode -o out/print.gcode --loglevel 1 "$@" > log.txt 2>&1
    code=$?
    grep -v "^\[" log.txt | sed "s|$WORK/||g"
    echo "exit code: $code"
    echo "files in out/: $(ls out | tr '\n' ' ')"
    if [ -f out/print.gcode ]; then
        echo "objects in G-code order (from the '; printing object' labels):"
        sed -n '/^;LAYER_CHANGE/,$p' out/print.gcode | grep "^; printing object" | uniq | sed 's/^/  /'
    fi
    echo
}
run_export() {
    echo "\$ prusa-slicer <CORE One profiles> --complete-objects --merge --export-3mf -o out/model.3mf $*"
    rm -rf out; mkdir out
    "$BIN" "${PROFILES[@]}" --complete-objects --merge --export-3mf -o out/model.3mf --loglevel 1 "$@" > log.txt 2>&1
    code=$?
    grep -v "^\[" log.txt | sed "s|$WORK/||g"
    echo "exit code: $code"
    echo "files in out/: $(ls out | tr '\n' ' ')"
    echo
}
echo "# A tall box given first and a low box, arranged by the CLI."
run tall.stl low.stl
run --fail-on-sequential-collision tall.stl low.stl
echo "# A bar longer than the bed, without and with --arrange-rotations."
run bar.stl
run --arrange-rotations --fail-on-sequential-collision bar.stl
echo "# The bar with --save: nothing may be written when the arrange fails (--save writes to the -o path)."
run --save out/config.json bar.stl
echo "# The bar and the low box merged, then scaled to half: the arrange before slicing sees the scaled bar."
run --scale 0.5 --fail-on-sequential-collision bar.stl low.stl
echo "# Without slicing: the bar merged with the low box and exported as a 3MF, then the same scaled to half."
run_export bar.stl low.stl
run_export --scale 0.5 bar.stl low.stl
echo "# An explicit placement (--duplicate-grid, --align-xy) is kept in the model export; the arrange still checks the bar."
run_export --duplicate-grid 2,1 --align-xy 20,20 tall.stl
run_export --duplicate-grid 2,1 --align-xy 20,20 bar.stl
rm -rf "$WORK"

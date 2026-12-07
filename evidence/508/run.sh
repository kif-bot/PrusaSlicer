#!/bin/bash
# Usage: run.sh <launcher binary>. Prints a transcript.
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
WORK=$(mktemp -d); export HOME=$WORK/home; mkdir -p $HOME
cd "$WORK"
python3 - <<'PY'
v=[(0,0,0),(20,0,0),(20,20,0),(0,20,0),(0,0,20),(20,0,20),(20,20,20),(0,20,20)]
f=[(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
with open("cube.stl","w") as o:
    o.write("solid cube\n")
    for a,b,c in f:
        o.write(" facet normal 0 0 0\n  outer loop\n")
        for i in (a,b,c): o.write("   vertex %d %d %d\n"%v[i])
        o.write("  endloop\n endfacet\n")
    o.write("endsolid cube\n")
PY
PROFILES=(--printer-profile "Prusa MK3 0.4" --print-profile "0.20mm QUALITY @MK3 0.4")
run() {
    echo "\$ prusa-slicer --export-gcode -o out/print.gcode <MK3 printer and print profiles> $*"
    rm -rf out; mkdir out
    "$BIN" "${PROFILES[@]}" --export-gcode -o out/print.gcode --loglevel 1 "$@" > log.txt 2>&1
    code=$?
    grep -v "^\[" log.txt | sed "s|$WORK/||g"
    echo "exit code: $code"
    if [ -f out/print.gcode ]; then
        echo "  out/print.gcode: $(grep -m1 '^; filament_type' out/print.gcode)"
    fi
    echo
}
echo "# cube.stl given after --material-profile."
run --material-profile "Prusament PLA @MK2.5_MK3 0.4" cube.stl
run --material-profile "Prusament PLA @MK2.5_MK3 0.4" "Prusament PETG @MK2.5_MK3 0.4" cube.stl
echo "# The forms that worked before still work."
run cube.stl --material-profile "Prusament PLA @MK2.5_MK3 0.4"
run --material-profile="Prusament PLA @MK2.5_MK3 0.4" cube.stl
run --material-profile "[Prusament PLA @MK2.5_MK3 0.4]" cube.stl
echo "# An empty list in brackets is followed by the input file and an option."
run --material-profile "[]" cube.stl --gcode-comments
run --material-profile "[Prusament PLA @MK2.5_MK3 0.4, ]" cube.stl
echo "\$ prusa-slicer --help | grep -A6 -- '--material-profile'"
"$BIN" --help 2>&1 | grep -A6 -- '--material-profile' | head -7
rm -rf "$WORK"

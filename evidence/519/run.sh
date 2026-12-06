#!/bin/bash
# Usage: run.sh <launcher binary>; run in a scratch directory. Prints a transcript.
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
PROFILES=(--printer-profile "Prusa MK3 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Prusament PLA @MK2.5_MK3 0.4")
run() {
    echo "\$ prusa-slicer cube.stl --export-gcode -o out/print.gcode <MK3 profiles> $*"
    rm -rf out; mkdir out
    "$BIN" cube.stl "${PROFILES[@]}" --export-gcode -o out/print.gcode --loglevel 1 "$@" > log.txt 2>&1
    code=$?
    grep -v "^\[" log.txt | sed "s|$WORK/||g"
    echo "exit code: $code"
    if [ -f out/print.gcode ]; then
        echo "  ; gcode_comments in out/print.gcode: $(grep -m1 '^; gcode_comments' out/print.gcode)"
    fi
    echo
}
echo "# cube.stl sliced with the profiles of Prusa MK3 0.4; gcode_comments is 0 in these profiles."
run --gcode-comments
run --no-gcode-comments
run --gcode-comments=false
run --gcode-comments=0
run --gcode-comments=true
run --gcode-comments --no-gcode-comments
run --no-gcode-comments --gcode-comments
run --gcode-comments=MK4
run --gcode-comments=yes
run --no-gcode-comments=false
run --gcode-comments=
run "--gcode-comments={}"
run --no-gcode-comments=
echo "\$ prusa-slicer --no-gcode-comments=false --help | head -1"
"$BIN" --no-gcode-comments=false --help 2>&1 | head -1
echo "exit code: ${PIPESTATUS[0]}"
echo
echo "\$ prusa-slicer --help-fff | grep -A1 -- '--gcode-comments'"
"$BIN" --help-fff 2>&1 | grep -A1 -- '--gcode-comments' | head -4
rm -rf "$WORK"

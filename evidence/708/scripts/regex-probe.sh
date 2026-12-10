#!/usr/bin/env bash
# A regular expression that compiles but exceeds the matching complexity on ordinary G-code.
# Usage: regex-probe.sh <slicer>
SLICER=$(readlink -f "$1"); H=$(mktemp -d); cd "$H"
python3 - <<'PY'
v = [(0,0,0),(20,0,0),(20,20,0),(0,20,0),(0,0,20),(20,0,20),(20,20,20),(0,20,20)]
f = [(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
with open("cube.stl", "w") as s:
    s.write("solid cube\n")
    for a, b, c in f:
        s.write("facet normal 0 0 0\nouter loop\n")
        for i in (a, b, c):
            s.write("vertex %d %d %d\n" % v[i])
        s.write("endloop\nendfacet\n")
    s.write("endsolid cube\n")
PY
HOME=$H "$SLICER" --datadir "$H/d" --gcode-substitutions "(.+)+ZZZZZ,x,r,n" --export-gcode -o out.gcode cube.stl > out.txt 2> err.txt
echo "exit code: $?"; grep -vE '^\[[0-9]{4}-' err.txt
cd /; rm -rf "$H"

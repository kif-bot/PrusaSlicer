#!/usr/bin/env bash
# Writes a project holding gcode_substitutions = "a" with the CLI, opens it in the desktop app,
# clicks Slice and records the result.
# Usage: gui-steps.sh <build dir> <output dir>   (run from the workdir root)
set -u
B=$1; OUT=$2; mkdir -p "$OUT"
H=$(mktemp -d)
python3 - "$H/cube.stl" <<'PY'
import sys
v = [(0,0,0),(20,0,0),(20,20,0),(0,20,0),(0,0,20),(20,0,20),(20,20,20),(0,20,20)]
f = [(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
with open(sys.argv[1], "w") as s:
    s.write("solid cube\n")
    for a, b, c in f:
        s.write("facet normal 0 0 0\nouter loop\n")
        for i in (a, b, c):
            s.write("vertex %d %d %d\n" % v[i])
        s.write("endloop\nendfacet\n")
    s.write("endsolid cube\n")
PY
HOME=$H "$B/src/slic3r-app-launcher/slic3r-app-launcher" --datadir "$H/d" --gcode-substitutions "a" --export-3mf -o "$H/substitutions.3mf" "$H/cube.stl" > /dev/null 2>&1
click() { echo "POST /mouse {\"action\":\"move\",\"x\":$1,\"y\":$2}" ; echo "POST /mouse {\"action\":\"down\",\"x\":$1,\"y\":$2}"; echo "POST /mouse {\"action\":\"up\",\"x\":$1,\"y\":$2}"; }
mapfile -t STEPS < <(click 1454 933; echo "sleep 40"; echo "GET /status")
bash "$(dirname "$0")/gui.sh" "$B" "$H/substitutions.3mf" "$OUT" "${STEPS[@]}"
echo "app alive after slicing: $(grep -c '"ready"' "$OUT/status.json" 2>/dev/null)"; cat "$OUT/step-4.json" 2>/dev/null; echo
rm -rf "$H"

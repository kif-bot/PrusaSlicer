#!/usr/bin/env bash
# Reproductions of issue #703 with the command line slicer.
# Usage: repro.sh <slicer executable> <output directory>
set -u
SLICER=$(readlink -f "$1")
OUT=$(readlink -f "$2")
mkdir -p "$OUT"
HOME_DIR=$(mktemp -d)
export HOME="$HOME_DIR" XDG_CONFIG_HOME="$HOME_DIR" XDG_CACHE_HOME="$HOME_DIR" SLIC3R_LOGLEVEL=1
cd "$OUT"
python3 - <<'PY'
# A 20 mm cube, ASCII STL.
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
: > summary.txt
run() {
    local name=$1; shift
    "$SLICER" --datadir "$HOME_DIR/datadir" --export-gcode -o "$name.gcode" "$@" cube.stl \
        > "$name.stdout.txt" 2> "$name.stderr.txt"
    local code=$?
    # Logs name the temporary directories, they are replaced by placeholders.
    sed -i -e "s|$HOME_DIR|<home>|g" -e "s|$OUT|<out>|g" "$name.stdout.txt" "$name.stderr.txt"
    {
        echo "== $name: $*"
        echo "exit code: $code"
        if [ -f "$name.gcode" ]; then
            echo "G-code written: yes"
            echo "extrusion moves with negative E: $(grep -cE '^G1 X.*E-' "$name.gcode")"
            echo "total positive E: $(grep -oE '^G1 .*E[0-9.]+' "$name.gcode" | sed -E 's/.*E//' | awk '{s+=$1} END {printf "%.0f", s}') mm"
            grep -E '^; (extrusion_multiplier|filament_diameter|bridge_flow_ratio|perimeters|infill_every_layers|extruder_clearance_radius|extruder_clearance_height) =' "$name.gcode"
        else
            echo "G-code written: no"
        fi
        echo "error output (without log lines):"
        grep -vE '^\[[0-9]{4}-' "$name.stderr.txt" | sed 's/^/    /'
    } >> summary.txt
}
run default
run extrusion_multiplier --extrusion-multiplier -1
run filament_diameter --filament-diameter 0.2
run bridge_flow_ratio --bridge-flow-ratio 0
run extruder_clearance --extruder-clearance-radius 0 --extruder-clearance-height 0 --complete-objects --duplicate 2
run perimeters --perimeters -2
run infill_every_layers --infill-every-layers 0
run layer_height --layer-height 0
rm -f ./*.gcode
rm -rf "$HOME_DIR"

#!/usr/bin/env bash
# Reproductions of the review round 1 cases of issue #703 with the command line slicer.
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
            grep -E '^; (support_material|support_material_style|support_material_extrusion_width|wipe_tower|wipe_tower_width|first_layer_extrusion_width|solid_infill_speed|first_layer_solid_infill_speed|fill_density|fill_pattern) =' "$name.gcode"
        else
            echo "G-code written: no"
        fi
        echo "error output (without log lines):"
        grep -vE '^\[[0-9]{4}-' "$name.stderr.txt" | sed 's/^/    /'
    } >> summary.txt
}
run default
run organic_support_negative_width --support-material everywhere --support-material-style organic --support-material-extrusion-width -0.5
run organic_support_no_flow --support-material everywhere --support-material-style organic --support-material-extrusion-width 0.01
run disabled_wipe_tower_zero_width --wipe-tower-width 0
run first_layer_extrusion_width --first-layer-extrusion-width 5
run first_layer_speed_negative_percent --solid-infill-speed 0 --first-layer-solid-infill-speed -10%
run full_density_lightning --fill-density 100% --fill-pattern lightning
run full_density_rectilinear --fill-density 100% --fill-pattern rectilinear
rm -f ./*.gcode
rm -rf "$HOME_DIR"

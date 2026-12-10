#!/usr/bin/env bash
# Reproductions of issue #708 with the command line slicer.
# Usage: repro.sh <slicer executable> <legacy 2.9.7 MK4S ini> <output directory>
set -u
SLICER=$(readlink -f "$1")
LEGACY_INI=$(readlink -f "$2")
OUT=$(readlink -f "$3")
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
# A PrusaSlicer 2.x print configuration with an incomplete substitution (2 values).
printf 'gcode_substitutions = "G1";"G0"\n' > substitutions.ini
: > summary.txt
# run <name> <arguments...>: the arguments end with the input file.
run() {
    local name=$1; shift
    "$SLICER" --datadir "$HOME_DIR/datadir" "$@" \
        > "$name.stdout.txt" 2> "$name.stderr.txt"
    local code=$?
    # Logs name the temporary directories, they are replaced by placeholders.
    sed -i -e "s|$HOME_DIR|<home>|g" -e "s|$OUT|<out>|g" -e "s|$(dirname "$LEGACY_INI")|<data>|g" \
        "$name.stdout.txt" "$name.stderr.txt"
    {
        echo "== $name: $*" | sed -e "s|$(dirname "$LEGACY_INI")|<data>|g"
        echo "exit code: $code"
        if ls "$name".gcode >/dev/null 2>&1; then
            echo "G-code written: yes"
            grep -E '^; gcode_substitutions =' "$name.gcode"
        else
            echo "G-code written: no"
        fi
        echo "error output (without log lines):"
        grep -vE '^\[[0-9]{4}-' "$name.stderr.txt" | sed 's/^/    /'
    } >> summary.txt
}
# --gcode-substitutions on the command line. The command line drops empty items of a list (#725),
# so every field of a substitution is given.
run empty --gcode-substitutions "" --export-gcode -o empty.gcode cube.stl
run empty_and_valid --gcode-substitutions "" --gcode-substitutions "M107,M107 ; replaced,i,n" --export-gcode -o empty_and_valid.gcode cube.stl
echo "empty_and_valid: lines replaced: $(grep -c '^M107 ; replaced' empty_and_valid.gcode 2>/dev/null)" >> summary.txt
run repeated_empty --gcode-substitutions "" --gcode-substitutions "" --export-gcode -o repeated_empty.gcode cube.stl
run one_value --gcode-substitutions "a" --export-gcode -o one_value.gcode cube.stl
run semicolons --gcode-substitutions "a;b;;" --export-gcode -o semicolons.gcode cube.stl
run five_values --gcode-substitutions "G1,G0,i,n,M107" --export-gcode -o five_values.gcode cube.stl
run invalid_regexp --gcode-substitutions "(,x,r,n" --export-gcode -o invalid_regexp.gcode cube.stl
run valid --gcode-substitutions "M107,M107 ; replaced,i,n" --export-gcode -o valid.gcode cube.stl
echo "valid: lines replaced: $(grep -c '^M107 ; replaced' valid.gcode 2>/dev/null)" >> summary.txt
# A 3MF project holding the malformed value (written without slicing), then sliced.
run project_export --gcode-substitutions "a" --export-3mf -o project.3mf cube.stl
run project --export-gcode -o project.gcode project.3mf
# A PrusaSlicer 2.x configuration holding the malformed value.
run legacy_ini --export-gcode -o legacy_ini.gcode --load "$LEGACY_INI" --load substitutions.ini cube.stl
rm -f ./*.gcode project.3mf
rm -rf "$HOME_DIR"

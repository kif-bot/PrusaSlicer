#!/bin/bash
# Runs the #82 CLI scenarios with the given CLI binary and writes a transcript.
# Usage: run.sh <cli-binary> <work-dir>
BIN=$1
WORK=$2
HERE=$(cd "$(dirname "$0")" && pwd)
rm -rf "$WORK" && mkdir -p "$WORK/models" "$WORK/out" && cd "$WORK"
python3 "$HERE/make_models.py" models
P=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --loglevel 0)

run() {
    echo "\$ prusa-slicer $*" | sed "s|--printer-profile.*--loglevel 0|<MK4 profiles>|"
    "$BIN" "$@" 2>&1 | grep -v '^\[20' | sed "s|$WORK/||g"
    echo "exit code: ${PIPESTATUS[0]}"
}
list() {
    echo "\$ ls $1"; ls "$1"
    for f in "$1"/*.gcode; do [ -f "$f" ] && echo "  $(basename "$f"): $(grep -c '^M486 A' "$f") object(s)"; done
    rm -rf "$1" && mkdir -p "$1"
}

echo "## 1. --merge: four 200x90 mm plates, two fit on one MK4 bed"
run "${P[@]}" --merge --export-gcode -o out/merge.gcode models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl
list out
echo
echo "## 2. Multi-bed 3MF project (the same four plates saved as a project)"
run "${P[@]}" --merge --export-3mf -o project.3mf models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl
run --export-gcode -o out/ project.3mf
list out
echo
echo "## 3. --bed: select beds of the project"
run --export-gcode --bed 2 -o out/second.gcode project.3mf
list out
run --export-gcode --bed 3 -o out/third.gcode project.3mf
list out
echo
echo "## 4. --output-filename-format with {bed_number}"
run --export-gcode --output-filename-format "plate{bed_number}.gcode" -o out/ project.3mf
list out
echo
echo "## 5. --dont-arrange: one cube on the bed, one far right of it"
run "${P[@]}" --merge --dont-arrange --export-gcode -o out/manual.gcode models/cube_inside.stl models/cube_outside.stl
list out
echo
echo "## 6. A 280x5 mm bar fits on the 250x210 mm bed only diagonally"
run "${P[@]}" --export-gcode -o out/bar.gcode models/bar_280x5.stl
list out
run "${P[@]}" --arrange-rotations --export-gcode -o out/bar.gcode models/bar_280x5.stl
list out
echo
echo "## 7. Two inputs without --merge into one --output file"
run "${P[@]}" --export-gcode -o out/both.gcode models/cube_a.stl models/cube_b.stl
list out

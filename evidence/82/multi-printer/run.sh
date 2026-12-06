#!/bin/bash
# Runs the CLI scenarios for the beds of several printers (#82) and writes a transcript.
# Usage: run.sh <cli-binary> <work-dir>
BIN=$1
WORK=$2
HERE=$(cd "$(dirname "$0")" && pwd)
rm -rf "$WORK" && mkdir -p "$WORK/models" "$WORK/out" && cd "$WORK"
python3 "$HERE/../make_models.py" models > /dev/null
FFF=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --loglevel 0)

run() {
    local shown=() a
    for a in "$@"; do [[ "$a" =~ [[:space:]{}*] ]] && shown+=("'$a'") || shown+=("$a"); done
    echo "\$ prusa-slicer ${shown[*]}"
    "$BIN" --loglevel 0 "$@" 2>&1 | grep -v '^\[20' | sed "s|$WORK/||g"
    echo "exit code: ${PIPESTATUS[0]}"
}
show() {
    echo "\$ ls $1  (with the printer model the file was sliced for)"
    (cd "$1" && find . -mindepth 1 -type f | sort | sed 's|^\./||' | while read -r f; do
        echo "  $f: $(grep -m 1 '^; printer_model = ' "$f" || echo 'no printer model')"
    done)
    rm -rf "$1" && mkdir -p "$1"
}

# Two 200x90 mm plates fit on one MK4 bed: four of them make a project with two beds.
"$BIN" "${FFF[@]}" --merge --export-3mf -o two_beds.3mf models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl > /dev/null 2>&1
MK39=(--printer-profile "Prusa MK3.9 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
"$BIN" --loglevel 0 "${MK39[@]}" --export-3mf -o mk39.3mf models/cube_a.stl > /dev/null
# Two printers, one bed each: MK4 and MK3.9 (same bed size), and MK4 twice.
python3 "$HERE/make_two_printers.py" two_beds.3mf two_printers.3mf mk39.3mf
python3 "$HERE/make_two_printers.py" two_beds.3mf twins.3mf

echo "## 1. Printers Prusa MK4 0.4 and Prusa MK3.9 0.4, one bed each"
run --export-gcode -o out/print.gcode two_printers.3mf
show out
echo
echo "## 2. Two printers of the same name"
run --export-gcode -o out/print.gcode twins.3mf
show out
echo
echo "## 3. Output filename format with both placeholders, with one of them, with none"
run --export-gcode --output-filename-format "{printer_name}-{bed_number}.gcode" -o out/ two_printers.3mf
run --export-gcode --output-filename-format "part{bed_number}.gcode" -o out/ two_printers.3mf
run --export-gcode --output-filename-format "{printer_name}.gcode" -o out/ two_printers.3mf
run --export-gcode --output-filename-format "job.gcode" -o out/ two_printers.3mf
show out
echo
echo "## 4. A format that reads both placeholders but makes one name"
run --export-gcode --output-filename-format '{if printer_name == ""}none{else}part{endif}{bed_number}.gcode' -o out/ two_printers.3mf
show out
echo
echo "## 5. --bed"
run --export-gcode --bed "Prusa MK3.9 0.4:1" -o out/print.gcode two_printers.3mf
show out
run --export-gcode --bed "Prusa MK4 0.4_2:1,Prusa MK4 0.4:1" -o out/print.gcode twins.3mf
show out
run --export-gcode --bed 1 -o out/print.gcode two_printers.3mf
run --export-gcode --bed "Prusa XL 0.4:1" -o out/print.gcode two_printers.3mf
run --export-gcode --bed "Prusa MK4 0.4:2" -o out/print.gcode two_printers.3mf
show out

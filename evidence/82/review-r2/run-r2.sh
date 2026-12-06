#!/bin/bash
# Runs the CLI scenarios of review round 2 of the #82 PR and writes a transcript.
# Usage: run-r2.sh <cli-binary> <work-dir>
BIN=$1
WORK=$2
HERE=$(cd "$(dirname "$0")" && pwd)
rm -rf "$WORK" && mkdir -p "$WORK/models" "$WORK/out" && cd "$WORK"
python3 "$HERE/../make_models.py" models
P=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --loglevel 0)

run() {
    local shown=() a
    for a in "$@"; do [[ "$a" =~ [[:space:]{}] ]] && shown+=("'$a'") || shown+=("$a"); done
    echo "\$ prusa-slicer ${shown[*]}" | sed "s|--printer-profile.*--loglevel 0|<MK4 profiles>|"
    "$BIN" "$@" 2>&1 | grep -v '^\[20' | sed "s|$WORK/||g"
    echo "exit code: ${PIPESTATUS[0]}"
}
list() {
    echo "\$ ls -R $1"
    (cd "$1" && find . -type f -o -type l | sort | sed 's|^\./||')
    for f in $(find "$1" -type f | sort); do
        case "$(head -c 4 "$f")" in
            GCDE) echo "  ${f#$1/}: binary G-code" ;;
            *) [ -n "$(grep -m1 '^M486 A' "$f")" ] && echo "  ${f#$1/}: ASCII G-code, $(grep -c '^M486 A' "$f") object(s)" ;;
        esac
    done
    rm -rf "$1" && mkdir -p "$1"
}

# A project with two occupied beds: four 200x90 mm plates, two fit on one MK4 bed.
"$BIN" "${P[@]}" --merge --export-3mf -o project.3mf models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl > /dev/null 2>&1

echo "## B2. An output name without extension is an ASCII G-code, whatever -o says"
run --export-gcode --bed 1 --output-filename-format "job" -o out/result.bgcode project.3mf
list out
echo
echo "## B1. A name and a symbolic link to it are one file, also before the file exists"
ln -s part.gcode out/alias.gcode
run --export-gcode --output-filename-format "{if bed_number == 1}part{else}alias{endif}.gcode" -o out/ project.3mf
echo "\$ ls -l out"
(cd out && find . -mindepth 1 | sort | sed 's|^\./||' | while read -r f; do
    if [ -L "$f" ]; then echo "$f -> $(readlink "$f")"; else echo "$f ($(stat -c %s "$f") bytes)"; fi
done)
list out
echo
echo "## B1. A collision found after slicing leaves nothing behind, existing files are kept"
echo "previous result" > out/existing.gcode
run --export-gcode --output-filename-format "{if bed_number == 2}part{total_toolchanges * 0}{else}part0{endif}.gcode" -o out/ project.3mf
echo "\$ ls out; cat out/existing.gcode"
(cd out && find . -type f | sort | sed 's|^\./||'; cat existing.gcode)
rm -rf out && mkdir -p out
echo
echo "## S1. Names differing only in case are two files on a case-sensitive file system"
run --export-gcode --output-filename-format "{if bed_number == 1}Part{else}part{endif}.gcode" -o out/ project.3mf
list out
mkdir -p models/a models/b && cp models/cube_a.stl models/a/Part.stl && cp models/cube_b.stl models/b/part.stl
run --export-stl -o out/ models/a/Part.stl models/b/part.stl
echo "\$ ls out"
(cd out && find . -type f | sort | sed 's|^\./||')
rm -rf out && mkdir -p out
echo
echo "## S4. \"bed_number\" in a string literal is not the bed number placeholder"
run --export-gcode --output-filename-format '{"bed_number"}.gcode' -o out/ project.3mf
list out

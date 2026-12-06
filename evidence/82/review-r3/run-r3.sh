#!/bin/bash
# Runs the CLI scenarios of review round 3 of the #82 PR and writes a transcript.
# Usage: run-r3.sh <cli-binary> <work-dir>
BIN=$1
WORK=$2
HERE=$(cd "$(dirname "$0")" && pwd)
rm -rf "$WORK" && mkdir -p "$WORK/models" "$WORK/out" && cd "$WORK"
python3 "$HERE/../make_models.py" models
FFF=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --loglevel 0)

run() {
    local shown=() a
    for a in "$@"; do [[ "$a" =~ [[:space:]{}] ]] && shown+=("'$a'") || shown+=("$a"); done
    echo "\$ prusa-slicer ${shown[*]}" | sed -e "s|--printer-profile 'Prusa MK4.*--loglevel 0|<MK4 profiles>|"
    "$BIN" "$@" 2>&1 | grep -v '^\[20' | sed "s|$WORK/||g"
    echo "exit code: ${PIPESTATUS[0]}"
}
show() {
    echo "\$ ls -l $1"
    (cd "$1" && find . -mindepth 1 | sort | sed 's|^\./||' | while read -r f; do
        if [ -L "$f" ]; then echo "  $f -> $(readlink "$f")";
        else echo "  $f: mode $(stat -c %a "$f"), $(stat -c %s "$f") bytes, \"$(head -c 24 "$f" | tr -c '[:print:]' '.')\""; fi
    done)
}

# A project with two occupied beds: four 200x90 mm plates, two fit on one MK4 bed.
"$BIN" "${FFF[@]}" --merge --export-3mf -o project.3mf models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl > /dev/null 2>&1

echo "## B1. A failing export never removes the file of another export"
echo "# Export A slices a cube without perimeters, solid layers and infill into out/job.gcode, which"
echo "# fails while slicing (the print is empty). Meanwhile export B (emulated) exports into the same"
echo "# name as soon as it sees an empty out/job.gcode: through a temporary file and a rename, like the"
echo "# G-code export does."
(
    while [ ! -f a.done ]; do
        if [ -f out/job.gcode ] && [ ! -s out/job.gcode ]; then
            printf 'result of export B\n' > out/.b.tmp && mv out/.b.tmp out/job.gcode
            echo "export B: replaced the empty out/job.gcode by its result while export A ran"
            exit 0
        fi
        sleep 0.001
    done
    echo "export B: saw no empty out/job.gcode while export A ran"
) > b.log &
B=$!
run "${FFF[@]}" --perimeters 0 --top-solid-layers 0 --bottom-solid-layers 0 --fill-density 0 --export-gcode -o out/job.gcode models/cube_a.stl
touch a.done
wait "$B"
cat b.log
show out
rm -rf out a.done b.log && mkdir -p out
echo
echo "## B2. A symbolic link to a file that does not exist yet and that file are one file, in either order"
ln -s part.gcode out/alias.gcode
for format in "{if bed_number == 1}part{else}alias{endif}.gcode" "{if bed_number == 1}alias{else}part{endif}.gcode"; do
    run --export-gcode --output-filename-format "$format" -o out/ project.3mf
    show out
done
rm -rf out && mkdir -p out
echo
echo "## S1. With umask 0222, every writer creates its read-only output and writes into it"
umask 0222
run "${FFF[@]}" --export-stl -o out/ models/cube_a.stl
run "${FFF[@]}" --export-obj -o out/ models/cube_a.stl
run "${FFF[@]}" --export-3mf -o out/ models/cube_a.stl
run "${FFF[@]}" --export-gcode -o out/ models/cube_a.stl
umask 0022
show out

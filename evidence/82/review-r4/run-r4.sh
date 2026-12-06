#!/bin/bash
# Runs the CLI scenarios of review round 4 of the #82 PR and writes a transcript.
# Usage: run-r4.sh <cli-binary> <work-dir>
BIN=$1
WORK=$2
HERE=$(cd "$(dirname "$0")" && pwd)
rm -rf "$WORK" && mkdir -p "$WORK/models" "$WORK/out" && cd "$WORK"
python3 "$HERE/../make_models.py" models
FFF=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --loglevel 0)

run() {
    local shown=() a
    for a in "$@"; do [[ "$a" =~ [[:space:]{}*] ]] && shown+=("'$a'") || shown+=("$a"); done
    echo "\$ prusa-slicer ${shown[*]}" | sed -e "s|--printer-profile 'Prusa MK4.*--loglevel 0|<MK4 profiles>|"
    "$BIN" "$@" 2>&1 | grep -v '^\[20' | sed "s|$WORK/||g"
    echo "exit code: ${PIPESTATUS[0]}"
}
show() {
    echo "\$ ls -l $1"
    (cd "$1" && find . -mindepth 1 | sort | sed 's|^\./||' | while read -r f; do
        if [ -L "$f" ]; then echo "  $f -> $(readlink "$f")";
        elif [ -d "$f" ]; then echo "  $f/";
        else echo "  $f: $(stat -c %s "$f") bytes, \"$(head -c 24 "$f" | tr -c '[:print:]' '.')\""; fi
    done)
}

# A project with two occupied beds: four 200x90 mm plates, two fit on one MK4 bed.
"$BIN" "${FFF[@]}" --merge --export-3mf -o project.3mf models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl > /dev/null 2>&1

echo "## F1. More distinct outputs than the process may open files"
echo "# 100 small models converted to OBJ, one file each, with the descriptor limit lowered to 64."
mkdir -p input
for i in $(seq -w 0 99); do cp models/cube_a.stl "input/model_$i.stl"; done
(
    ulimit -n 64
    echo "\$ ulimit -n"
    ulimit -n
    echo "\$ prusa-slicer --export-obj -o out/ input/model_00.stl ... input/model_99.stl"
    "$BIN" --export-obj -o out/ input/model_*.stl > f1.log 2>&1
    echo "exit code: $?"
    grep -v '^\[20' f1.log | sed "s|$WORK/||g" | grep -v '^File exported' || true
    echo "($(grep -c '^File exported' f1.log) lines 'File exported to out/model_NN.obj')"
    rm -f f1.log
)
echo "\$ ls out | wc -l"
ls out | wc -l
rm -rf out && mkdir -p out
echo
echo "## F2a. A single output named by a symbolic link to a file in a removed directory"
echo "# out/job.gcode names out/retired/job.gcode; out/retired was removed since."
ln -s retired/job.gcode out/job.gcode
show out
run "${FFF[@]}" --export-gcode --output-filename-format stage.gcode -o out/job.gcode models/cube_a.stl
show out
rm -rf out && mkdir -p out/sub
echo
echo "## F2b. Two beds named by such a link and by another name of the link"
ln -s retired/job.gcode out/job.gcode
run --export-gcode --output-filename-format "{if bed_number == 1}job{else}sub/../job{endif}.gcode" -o out/ project.3mf
show out

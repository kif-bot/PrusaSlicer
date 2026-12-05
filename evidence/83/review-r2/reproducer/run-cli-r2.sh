#!/bin/bash
# Runs the command line reproducers of the second review round of epic #3.
# Usage: run-cli-r2.sh LAUNCHER OUTDIR   (run from the directory with this script)
B=$1; O=$2
rm -rf "$O" work; mkdir -p "$O" work/out
export HOME=$PWD/work/home; mkdir -p "$HOME"
python3 gen_models_r2.py work/models
cd work
P=(--datadir dd --loglevel 1 --printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
run() { # run FILE TITLE ARGS...
  local f=$1 t=$2; shift 2
  local shown="" a; for a in "$@"; do case "$a" in *" "*) shown+=" \"$a\"";; *) shown+=" $a";; esac; done
  { echo "# $t"; echo "\$ prusa-slicer$shown"; "$B" "$@" > raw.txt 2>&1; rc=$?
    # drop timestamped log lines, keep the program output
    sed 's/\x1b\[[0-9;]*m//g' raw.txt | grep -v -P '^\[20[^\]]*\] \[(info|warning|error)\] \[(?!Assert\.cpp)' \
      | sed 's/^\[20[0-9-]* [0-9:.]*\] //' | grep -v '^ *at \|^#[ 0-9]' | head -40
    [ $rc -ge 128 ] && echo "(process killed by signal $((rc-128)))"
    echo "exit code: $rc"; echo; } >> "../$O/$f"
}
# #81 part count of meshes with an inconsistent winding
run 81.txt "Moebius strip, triangle 12 reversed (1 part)" --datadir dd --loglevel 1 --info models/moebius_reversed12.stl
run 81.txt "the same strip and a separate cube with a sliver (2 parts)" --datadir dd --loglevel 1 --info models/moebius_reversed12_and_cube_with_sliver.stl
run 81.txt "Moebius strip (1 part)" --datadir dd --loglevel 1 --info models/moebius.stl
run 81.txt "cube (control, 1 part)" --datadir dd --loglevel 1 --info models/cube20.stl
# #83 failures that still exited with 0
run 83.txt "slicing without an input file" "${P[@]}" --export-gcode -o out/
run 83.txt "slicing an input file that cannot be loaded" "${P[@]}" --export-gcode -o out/ models/invalid.stl
ln -sf /dev/full out/write-failure.stl
run 83.txt "STL export into an output that fails on write (symbolic link to /dev/full)" "${P[@]}" --export-stl -o out/write-failure.stl models/cube20.stl
mkdir -p dd-cache/cache/bundle_cache
run 83.txt "preset cache generation with a directory in place of the cache file" --datadir dd-cache --loglevel 1 --generate-preset-cache
run 83.txt "configuration schema export into a missing folder" --datadir dd --loglevel 1 --export-config-schema out/missing/schema.json
{ echo "\$ ls out/missing/schema.json"; ls out/missing/schema.json 2>&1 | sed 's/^ls: //'; echo; } >> "../$O/83.txt"
run 83.txt "configuration schema export (control)" --datadir dd --loglevel 1 --export-config-schema out/schema.json
{ echo "\$ test -s out/schema.json && echo written"; test -s out/schema.json && echo written; echo; } >> "../$O/83.txt"
run 83.txt "successful slicing (control)" "${P[@]}" --export-gcode -o out/cube.gcode models/cube20.stl
cd ..; sed -i "s#$PWD/work/##g; s#$PWD/##g" "$O"/*.txt

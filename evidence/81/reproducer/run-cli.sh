#!/bin/bash
# Runs the E03 command line reproducers with the given launcher binary.
# Usage: run-cli.sh LAUNCHER OUTDIR   (run from the evidence-3 directory)
B=$1; O=$2
rm -rf "$O" work; mkdir -p "$O" work/out
export HOME=$PWD/work/home; mkdir -p "$HOME"
python3 gen_models.py work/models
cd work
P=(--datadir dd --loglevel 1 --printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
run() { # run FILE TITLE ARGS...
  local f=$1 t=$2; shift 2
  local shown="" a; for a in "$@"; do case "$a" in *" "*) shown+=" \"$a\"";; *) shown+=" $a";; esac; done
  { echo "\$ prusa-slicer$shown"; "$B" "$@" > raw.txt 2>&1; rc=$?
    # drop timestamped log lines and the stack trace detail, keep the program output
    sed 's/\x1b\[[0-9;]*m//g' raw.txt | grep -v -P '^\[20[^\]]*\] \[(info|warning|error)\] \[(?!Assert\.cpp)' \
      | sed 's/^\[20[0-9-]* [0-9:.]*\] //' | grep -v '^ *at \|^#[ 0-9]' | head -40
    [ $rc -ge 128 ] && echo "(process killed by signal $((rc-128)))"
    echo "exit code: $rc"; echo; } >> "../$O/$f"
}
PP=$(printf '%q ' "${P[@]}")
# #83 exit codes
run 83.txt "objects outside of the print volume" "${P[@]}" --scale 100 --export-gcode -o out/huge.gcode models/cube20.stl
run 83.txt "3MF export fails" "${P[@]}" --export-3mf -o out/missing-dir/cube.3mf models/cube20.stl
run 83.txt "STL export fails" "${P[@]}" --export-stl -o out/missing-dir/cube.stl models/cube20.stl
run 83.txt "SLA export with an FFF printer" "${P[@]}" --export-sla -o out/cube.sl1 models/cube20.stl
run 83.txt "info without input" "${P[@]}" --info
run 83.txt "query profiles of unknown printer" --datadir dd --loglevel 1 --query-print-tool-filament-profiles --printer-profile "No Such Printer"
run 83.txt "query output cannot be written" --datadir dd --loglevel 1 --query-printer-models -o out/missing-dir/printers.json
run 83.txt "successful slicing (control)" "${P[@]}" --export-gcode -o out/cube.gcode models/cube20.stl
# #314 G-code export into a missing folder
run 314.txt "gcode into missing folder" "${P[@]}" --export-gcode -o out/missing-dir/cube.gcode models/cube20.stl
# #81 --info of non-manifold STL files
run 81.txt "info cube with sliver" --datadir dd --loglevel 1 --info models/cube_with_sliver.stl
run 81.txt "info moebius" --datadir dd --loglevel 1 --info models/moebius.stl
run 81.txt "info cube (control)" --datadir dd --loglevel 1 --info models/cube20.stl
# #80 thumbnails of a 3MF without a stored preview (documentation only, needs-human)
run 80.txt "export 3mf" "${P[@]}" --export-3mf -o out/cube.3mf models/cube20.stl
{ echo "\$ unzip -l out/cube.3mf | grep -ci thumbnail"; unzip -l out/cube.3mf | grep -ci thumbnail; } >> "../$O/80.txt"
run 80.txt "slice 3mf" --datadir dd --loglevel 1 --export-gcode -o out/from3mf.gcode out/cube.3mf
{ echo; echo "\$ grep '^; thumbnails = ' out/from3mf.gcode"; grep '^; thumbnails = ' out/from3mf.gcode; echo "\$ grep -c '^; thumbnail.* begin' out/from3mf.gcode"; grep -c '^; thumbnail.* begin' out/from3mf.gcode; } >> "../$O/80.txt"
# #82 merge of four 200x90 mm plates on a 250x210 mm bed (documentation only, needs-human)
run 82.txt "merge" "${P[@]}" --merge --export-gcode -o out/merge.gcode models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl
{ echo "\$ grep -c '^M486 A' out/merge.gcode   # objects defined in the G-code"; grep -c '^M486 A' out/merge.gcode; } >> "../$O/82.txt"
run 82.txt "merge 3mf" "${P[@]}" --merge --export-3mf -o out/merge.3mf models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl models/plate_200x90.stl
mkdir -p ../$O/files; cp out/merge.3mf ../$O/files/ 2>/dev/null
cd ..; sed -i "s#$PWD/work/##g; s#$PWD/##g" "$O"/*.txt

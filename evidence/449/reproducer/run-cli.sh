#!/bin/bash
# Prints the --info report of the three facet orders of the #449 reproducer.
# Usage: run-cli.sh LAUNCHER OUTFILE   (run from the directory holding make_stl.py)
B=$1; O=$2
rm -rf work; mkdir -p work/models work/home
export HOME=$PWD/work/home
python3 make_stl.py work/models
cd work
: > "../$O"
for o in a b c; do
  { echo "\$ prusa-slicer --info models/tetrahedra-order-$o.stl"
    "$B" --info "models/tetrahedra-order-$o.stl" > raw.txt 2>&1; rc=$?
    # drop timestamped log lines of the headless machine, keep the program output
    sed 's/\x1b\[[0-9;]*m//g' raw.txt | grep -v '^\[20[0-9-]* [0-9:.]*\] '
    echo "exit code: $rc"; echo; } >> "../$O"
done

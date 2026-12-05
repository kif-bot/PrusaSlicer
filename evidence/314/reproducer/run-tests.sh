#!/bin/bash
# Runs the E03 unit tests of the given build tree; OUTDIR receives the reports.
# Usage: run-tests.sh BUILD_DIR SOURCE_DIR OUTDIR
BD=$1; SD=$(cd "$2" && pwd); O=$3; mkdir -p "$O"
( cd "$SD/src/slic3r-app-cli"
  for t in "CLI fails when the G-code cannot be written" "CLI fails when a model export fails" "CLI fails to export SLA slices for an FFF printer" "CLI fails to show model info without an input file" "CLI fails to query the profiles of an unknown printer" "CLI fails when the queried printer models cannot be written" "CLI fails for objects scaled outside the print volume instead of freezing" "CLI does not export G-code for an SLA printer"; do
    echo "\$ slic3r-app-cli-tests \"$t\""
    "$BD/src/slic3r-app-cli/slic3r-app-cli-tests" "$t" > raw.txt 2>&1; rc=$?
    sed 's/\x1b\[[0-9;]*m//g' raw.txt | grep -v -P '^\[20[^\]]*\] \[(info|warning|error)\] \[(?!Assert\.cpp)' | sed 's/^\[20[0-9-]* [0-9:.]*\] //' | grep -v '^ *at \|^#[ 0-9]\|^Randomness\|^Filters:'
    [ $rc -ge 128 ] && echo "(process killed by signal $((rc-128)))"
    echo "exit code: $rc"; echo
  done; rm -f raw.txt ) > "$O/cli-tests.txt"
( "$BD/src/slic3r-shared/slic3r-shared-tests" "[stl]" 2>&1 | grep -v '^Randomness\|^Filters:'; echo "exit code: ${PIPESTATUS[0]}" ) > "$O/stl-tests.txt"
sed -i "s#$SD/##g; s#/tmp/slic3r-cli-test-[0-9a-f-]*/#<tmp>/#g; s#/tmp/slic3r-stl-test-[0-9a-f-]*/#<tmp>/#g" "$O"/*.txt

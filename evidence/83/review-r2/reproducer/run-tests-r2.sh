#!/bin/bash
# Runs the unit tests added in the second review round of epic #3.
# Usage: run-tests-r2.sh BUILD_DIR SOURCE_DIR OUTDIR
BD=$(cd "$1" && pwd); SD=$(cd "$2" && pwd); O=$3; mkdir -p "$O"
filter() { sed 's/\x1b\[[0-9;]*m//g' | grep -v -P '^\[20[^\]]*\] \[(info|warning|error)\] \[(?!Assert\.cpp)' | sed 's/^\[20[0-9-]* [0-9:.]*\] //' | grep -v '^ *at \|^#[ 0-9]\|^Randomness\|^Filters:'; }
( cd "$SD/src/slic3r-app-cli"
  for t in "CLI fails to slice without a loaded input file" "CLI fails when writing the exported STL fails" "CLI fails when the preset cache cannot be written" "CLI fails when the configuration schema cannot be written"; do
    echo "\$ slic3r-app-cli-tests \"$t\""
    "$BD/src/slic3r-app-cli/slic3r-app-cli-tests" "$t" > raw.txt 2>&1; rc=$?
    filter < raw.txt
    [ $rc -ge 128 ] && echo "(process killed by signal $((rc-128)))"
    echo "exit code: $rc"; echo
  done; rm -f raw.txt ) > "$O/cli-tests.txt"
( cd "$SD/src/slic3r-shared"
  for t in "STL import counts the parts independently of the facet winding" "STL export reports a failure to write into an opened file" "PresetBundle caching reports a failure to write the cache file"; do
    echo "\$ slic3r-shared-tests \"$t\""
    "$BD/src/slic3r-shared/slic3r-shared-tests" "$t" > raw.txt 2>&1; rc=$?
    filter < raw.txt
    [ $rc -ge 128 ] && echo "(process killed by signal $((rc-128)))"
    echo "exit code: $rc"; echo
  done; rm -f raw.txt ) > "$O/shared-tests.txt"
sed -i "s#$SD/##g; s#$BD/##g; s#/tmp/slic3r-cli-test[s]*-[0-9a-f-]*/#<tmp>/#g; s#/tmp/slic3r-stl-test-[0-9a-f-]*/#<tmp>/#g" "$O"/*.txt

#!/bin/bash
# Runs the #449 unit tests of the given build tree.
# Usage: run-tests.sh BUILD_DIR OUTDIR
BD=$1; O=$2; mkdir -p "$O"
( "$BD/src/slic3r-biz-algorithms/slic3r-biz-algorithms-tests" "[face_neighbors]" 2>&1 | grep -v '^Randomness\|^Filters:'; echo "exit code: ${PIPESTATUS[0]}" ) > "$O/face-neighbors-tests.txt"
( "$BD/src/slic3r-shared/slic3r-shared-tests" "[stl]" 2>&1 | grep -v '^Randomness\|^Filters:'; echo "exit code: ${PIPESTATUS[0]}" ) > "$O/stl-tests.txt"

#!/bin/bash
# Runs the new tests of #450 one by one (an abort ends the whole test binary): run-tests.sh <build-dir>
T=$1/src/slic3r-shared/slic3r-shared-tests
for name in \
    "Result export finalizer reports a missing temporary folder" \
    "Result export finalizer reports a temporary folder that is not a folder" \
    "3MF store reports a failure to write the model into the archive" \
    "Local export reports a prepared file that cannot be read" \
    "Local export moves the prepared file into the destination" \
    "Result export finalizer reports a failure to flush the G-code" \
    "Result export finalizer writes the G-code"; do
    echo "\$ slic3r-shared-tests \"$name\""
    "$T" "$name" 2>&1 | grep -E "^(All tests passed|test cases:|.*FAILED|.*SIGABRT|.*terminate|.*Assertion|.*Abort|Fatal|.*fatal)" | grep -v '^\[20' | sed 's|/[^ ]*/src/|src/|' | head -6
    echo "exit code: ${PIPESTATUS[0]}"; echo
done

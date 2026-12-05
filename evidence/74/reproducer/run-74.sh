#!/bin/bash
# Runs the #74 reproducer with the whole output; usage: run-74.sh BUILD_DIR
B=$1
cd "$(dirname "$0")/.."
for c in "layer height with tool print presets" "layer height without tool print presets"; do
    echo "\$ $B/src/slic3r-shared/slic3r-shared-tests \"Print and tool print presets can be saved with a custom layer height\" -c \"$c\""
    $B/src/slic3r-shared/slic3r-shared-tests "Print and tool print presets can be saved with a custom layer height" -c "$c" 2>&1 | grep -v "^\s*$" | grep -v "^~\|Catch2 v\|Run with -?"
    echo "exit status: ${PIPESTATUS[0]}"; echo
done

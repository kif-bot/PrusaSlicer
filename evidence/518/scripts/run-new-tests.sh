#!/bin/sh
# Runs the reproducers of #518; $1 = output prefix.
B=$(find build-prusaslicer3-u26 -name slic3r-shared-tests -type f | head -1)
echo "binary: $B"
"$B" '[ConcurrentSave]' > "$1-appconfig.txt" 2>&1; echo "exit code: $?" >> "$1-appconfig.txt"
"$B" 'Two instances which store at the same time*,A store which finds the files locked*' > "$1-presets.txt" 2>&1; echo "exit code: $?" >> "$1-presets.txt"
"$B" '[FileLock]' > "$1-filelock.txt" 2>&1; echo "exit code: $?" >> "$1-filelock.txt"

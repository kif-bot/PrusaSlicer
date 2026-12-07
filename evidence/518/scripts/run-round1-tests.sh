#!/bin/sh
# Runs the tests of #518 (PR #647); $1 = output prefix.
B=$(find build-prusaslicer3-u26 -name slic3r-shared-tests -type f | head -1)
echo "binary: $B"
"$B" '[ConcurrentSave]' > "$1-appconfig.txt" 2>&1; echo "exit code: $?" >> "$1-appconfig.txt"
"$B" 'Two instances which store at the same time*,A store which finds the files locked*,Two profiles which link the same printer configurations*,A store which cannot lock the files*,The last store of the printer configurations*' > "$1-presets.txt" 2>&1; echo "exit code: $?" >> "$1-presets.txt"
"$B" '[FileLock]' > "$1-filelock.txt" 2>&1; echo "exit code: $?" >> "$1-filelock.txt"
"$B" 'The test hook acts only before the replacement of its file' > "$1-atomicfile.txt" 2>&1; echo "exit code: $?" >> "$1-atomicfile.txt"

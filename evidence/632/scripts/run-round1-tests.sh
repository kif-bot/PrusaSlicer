#!/bin/sh
# Runs the tests of #632 (PR #649); $1 = output prefix.
S=$(find build-prusaslicer3-u26 -name slic3r-shared-tests -type f | head -1)
L=$(find build-prusaslicer3-u26 -name slic3r-app-launcher-tests -type f | head -1)
"$S" 'Destroying the settings does not save them*' > "$1-destructor.txt" 2>&1; echo "exit code: $?" >> "$1-destructor.txt"
"$S" '[AppServices]' > "$1-appservices.txt" 2>&1; echo "exit code: $?" >> "$1-appservices.txt"
"$L" 'Launcher saves the settings before it exits' > "$1-launcher.txt" 2>&1; echo "exit code: $?" >> "$1-launcher.txt"

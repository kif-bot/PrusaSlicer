#!/usr/bin/env bash
# Runs the E04 reproducers in the current source tree and writes the results to evidence-4/<LABEL>.
# Usage, from the root of a source tree with a Release build: evidence-4/reproducer/run-all.sh LABEL
set -u
LABEL=$1
BUILD=${BUILD:-build-prusaslicer3-u26}
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=$HERE/../$LABEL
mkdir -p "$OUT"
if [ "${GUI_ONLY:-0}" = 0 ]; then
"$BUILD/src/slic3r-shared/slic3r-shared-tests" "[Wildcards]" > "$OUT/tests-wildcards.txt" 2>&1
echo "wildcards tests exit $?" >> "$OUT/tests-wildcards.txt"
"$BUILD/src/slic3r-shared/slic3r-shared-tests" "[FileOpen]" > "$OUT/tests-fileopen.txt" 2>&1
echo "file open tests exit $?" >> "$OUT/tests-fileopen.txt"
fi
"$HERE/run-gui.sh" "$OUT/gui-stl" cube.stl > "$OUT/gui-stl.txt" 2>&1
"$HERE/run-gui.sh" "$OUT/gui-3mf" project.3mf > "$OUT/gui-3mf.txt" 2>&1
"$HERE/run-gui.sh" "$OUT/gui-mixed" CUBE.STL print.gcode > "$OUT/gui-mixed.txt" 2>&1
echo done

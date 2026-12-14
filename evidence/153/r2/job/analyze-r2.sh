#!/bin/bash
# Local: analyze.sh (metrics, table, per-layer diffs master vs r1 and r2), then per-layer diffs r1 vs r2.
# Usage: analyze-r2.sh SCRIPTS_DIR RESULTS_DIR(e17job/s4r2) OUT_DIR
set -u
SC=$1; R=$2; O=$3; HERE=$(cd "$(dirname "$0")" && pwd)
bash "$HERE/../s4/analyze.sh" "$SC" "$R" "$O"
mkdir -p "$O/diff-r1r2"
for c in $(ls "$R/out-r2"); do
  echo "$c r1->r2: $(python3 -B "$SC/s3diff.py" "$R/out-r1/$c/out.gcode.gz" "$R/out-r2/$c/out.gcode.gz" "$O/diff-r1r2/$c.json" | head -1)"
done | tee "$O/diff-r1r2-summary.txt"

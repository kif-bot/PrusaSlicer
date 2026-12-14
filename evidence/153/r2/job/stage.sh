#!/bin/bash
# Local: stage e17job/ for s4r2.sh into STAGE_DIR. Usage: stage.sh WORKTREE BASE_COMMIT STAGE_DIR
# BASE_COMMIT: master + S1 (#962) if merged by then, otherwise 3eb457e631. r1 = 4ad8521895.
set -eu
W=$1; BASE=$2; O=$3; HERE=$(cd "$(dirname "$0")" && pwd)
P=src/libslic3r/src/libslic3r
mkdir -p "$O/e17job/s4r2" "$O/e17job/models"
git -C "$W" show "$BASE:$P/GCode/ExtrusionOrder.cpp" > "$O/e17job/s4r2/ExtrusionOrder.master.cpp"
git -C "$W" show "$BASE:$P/Fill/Fill.cpp" > "$O/e17job/s4r2/Fill.master.cpp"
git -C "$W" show "4ad8521895:$P/GCode/ExtrusionOrder.cpp" > "$O/e17job/s4r2/ExtrusionOrder.r1.cpp"
git -C "$W" show "4ad8521895:$P/Fill/Fill.cpp" > "$O/e17job/s4r2/Fill.r1.cpp"
git -C "$W" rev-parse --short=10 "$BASE" > "$O/e17job/s4r2/base.txt"
cp "$HERE/cases.txt" "$O/e17job/s4r2/"; cp "$HERE/s4r2.sh" "$O/e17job/"
cp "$HERE/../../evidence/153/job/run.sh" "$O/e17job/"
cp "$HERE/../../evidence/153/models/"*.stl "$O/e17job/models/" 2>/dev/null || true
echo "staged base $(cat "$O/e17job/s4r2/base.txt") into $O"

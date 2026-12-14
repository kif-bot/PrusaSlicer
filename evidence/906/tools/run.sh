#!/usr/bin/env bash
# usage: run.sh <script.py> <out-dir> <variant>; run from the workdir root inside the build env.
set -u
export XDISP=${XDISP:-:172} TPORT=${TPORT:-18172}
export OUT=$2 APPHOME=$PWD/.apphome-$(basename "$2")
export PROJECT=$OUT/seq-$3.3mf
rm -rf "$APPHOME"; mkdir -p "$OUT"
export BUILD=${BUILD:-build}
"$(dirname "$0")/make_project.sh" "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" "$PROJECT" "$3" > "$OUT/make_project.log" 2>&1
python3 "$(dirname "$0")/$1" > "$OUT/run.log" 2>&1
echo "RUN_RC=$?" >> "$OUT/run.log"

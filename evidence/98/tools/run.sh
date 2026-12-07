#!/usr/bin/env bash
# usage: run.sh <script.py> <out-dir> [project.3mf]; run from the workdir root inside the build env.
set -u
export OUT=$2 APPHOME=$PWD/.apphome-$(basename "$2")
export PROJECT=${3:-$OUT/seq.3mf}
rm -rf "$APPHOME"; mkdir -p "$OUT"
BUILD=${BUILD:-build}
if [ ! -f "$PROJECT" ]; then
    "$(dirname "$0")/make_project.sh" "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" "$PROJECT" > "$OUT/make_project.log" 2>&1
fi
python3 "$(dirname "$0")/$1" > "$OUT/run.log" 2>&1
echo "RUN_RC=$?" >> "$OUT/run.log"

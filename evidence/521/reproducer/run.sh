#!/usr/bin/env bash
# usage: evidence-73/run.sh <script.py> <out-dir>; run from the workdir root inside the build env
set -u
export OUT=$2 APPHOME=$PWD/.apphome-$(basename "$2")
rm -rf "$APPHOME"; mkdir -p "$OUT"
python3 "$(dirname "$0")/$1" > "$OUT/run.log" 2>&1
echo "RUN_RC=$?" >> "$OUT/run.log"

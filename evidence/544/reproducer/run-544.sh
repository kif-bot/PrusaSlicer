#!/bin/sh
# Usage: run-544.sh <build dir> <out dir>: an XL 5T with presets, then "+", New project, closing all projects.
B=$1; O=$2
rm -rf "$O"; mkdir -p "$O"
python3 evidence-544/drive.py "$B" "$O" "$O/home" evidence-544/steps-544.json app.log 2>&1 | grep -v Openbox > "$O/drive.log"
echo RUN_DONE

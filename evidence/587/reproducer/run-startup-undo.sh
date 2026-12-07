#!/bin/sh
# Usage: run-startup-undo.sh <build dir> <out dir>: an XL 5T with presets, quit; start again with
# the same profile, import an STL, undo.
B=$1; O=$2
rm -rf "$O"; mkdir -p "$O/first" "$O/second"
python3 evidence-587/drive.py "$B" "$O/first" "$O/home" evidence-587/steps-startup-first.json app.log 2>&1 | grep -v Openbox > "$O/first/drive.log"
python3 evidence-587/drive.py "$B" "$O/second" "$O/home" evidence-587/steps-startup-second.json app.log 2>&1 | grep -v Openbox > "$O/second/drive.log"
echo RUN_DONE

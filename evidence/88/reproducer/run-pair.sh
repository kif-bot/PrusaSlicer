#!/bin/sh
# Usage: run-pair.sh <build dir> <out dir>: configures the printer and quits, then starts again.
B=$1; O=$2
rm -rf "$O"; mkdir -p "$O"
python3 evidence-88/drive.py "$B" "$O" "$O/home" evidence-88/steps-first.json app-first.log 2>&1 | grep -v Openbox > "$O/drive-first.log"
python3 evidence-88/drive.py "$B" "$O" "$O/home" evidence-88/steps-restart.json app-restart.log 2>&1 | grep -v Openbox > "$O/drive-restart.log"
echo PAIR_DONE

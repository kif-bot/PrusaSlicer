#!/bin/sh
# Usage: run-592.sh <build dir> <out dir>: the welcome wizard sets up an XL 5T with another nozzle
# in its fifth tool, quit; remove the stored selection (preset_selection.json); start again with
# the same profile.
B=$1; O=$2
rm -rf "$O"; mkdir -p "$O/first" "$O/second"
python3 evidence-592/drive.py "$B" "$O/first" "$O/home" evidence-592/steps-startup-first.json app.log 2>&1 | grep -v Openbox > "$O/first/drive.log"
find "$O/home" -name preset_selection.json -printf "%f\n" -delete > "$O/removed.txt"
find "$O/home" -name printer_configs.json -exec cp {} "$O/printer_configs.json" \;
python3 evidence-592/drive.py "$B" "$O/second" "$O/home" evidence-592/steps-592-second.json app.log 2>&1 | grep -v Openbox > "$O/second/drive.log"
echo RUN_DONE

#!/bin/sh
# Usage: [STRICT=--fail-on-sequential-collision] run_boxes.sh BUILD_DIR OUT_DIR
# A tall box behind a short one on the CORE One of the project, tall first.
B=$1; O=$2
CLI=$B/src/slic3r-app-launcher/slic3r-app-launcher
cd "$(dirname "$0")"
rm -rf "$O"; mkdir -p "$O/placed" "$O/arranged"
python3 -I make_boxes.py "$O"
HOME=$PWD/home-$O $CLI --save "$O/project-config.json" small-tree-2.3mf >/dev/null 2>&1
echo "### tall first, at their positions: --load project-config.json --dont-arrange --merge --export-gcode tall.stl short.stl"
HOME=$PWD/home-$O $CLI --load "$O/project-config.json" --complete-objects --no-binary-gcode --dont-arrange --merge --export-gcode --output "$O/placed/boxes.gcode" "$O/tall.stl" "$O/short.stl" 2>&1
echo "exit code: $?"
ls "$O/placed"
if [ -n "$STRICT" ]; then
  echo
  echo "### the same with $STRICT"
  mkdir -p "$O/placed-strict"
  HOME=$PWD/home-$O $CLI --load "$O/project-config.json" --complete-objects --no-binary-gcode --dont-arrange --merge --export-gcode $STRICT --output "$O/placed-strict/boxes.gcode" "$O/tall.stl" "$O/short.stl" 2>&1
  echo "exit code: $?"
  ls "$O/placed-strict"
fi
echo
echo "### arranged by the CLI: --load project-config.json --merge --export-gcode $STRICT tall.stl short.stl"
HOME=$PWD/home-$O $CLI --load "$O/project-config.json" --complete-objects --no-binary-gcode --merge --export-gcode $STRICT --output "$O/arranged/boxes.gcode" "$O/tall.stl" "$O/short.stl" 2>&1
echo "exit code: $?"
ls "$O/arranged"

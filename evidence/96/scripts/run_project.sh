#!/bin/sh
# Usage: [STRICT=--fail-on-sequential-collision] run_project.sh BUILD_DIR OUT_DIR
B=$1; O=$2
CLI=$B/src/slic3r-app-launcher/slic3r-app-launcher
rm -rf "$O"; mkdir -p "$O"
cd "$(dirname "$0")"
echo "### slic3r-app-launcher --export-gcode --complete-objects --no-binary-gcode small-tree-2.3mf"
HOME=$PWD/home-$O $CLI --export-gcode --complete-objects --no-binary-gcode --output "$O/project.gcode" small-tree-2.3mf 2>&1
echo "exit code: $?"
ls "$O"
echo
[ -n "$STRICT" ] || exit 0
echo "### the same with $STRICT"
mkdir -p "$O/strict"
HOME=$PWD/home-$O $CLI --export-gcode --complete-objects --no-binary-gcode $STRICT --output "$O/strict/project.gcode" small-tree-2.3mf 2>&1
echo "exit code: $?"
ls "$O/strict"

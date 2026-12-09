#!/bin/sh
# Usage: [STRICT=--fail-on-sequential-collision] run_arrange.sh BUILD_DIR OUT_DIR
# The objects of the project as STL files (tree first, as in the project), with the configuration
# of the project, arranged by the CLI (the default for model files; a loaded 3MF keeps its
# placement, as in 2.9.7).
B=$1; O=$2
CLI=$B/src/slic3r-app-launcher/slic3r-app-launcher
cd "$(dirname "$0")"
rm -rf "$O"; mkdir -p "$O/one-bed" "$O/all"
HOME=$PWD/home-$O $CLI --save "$O/project-config.json" small-tree-2.3mf >/dev/null 2>&1
echo "### bed 1 of the project: --load project-config.json --merge --export-gcode $STRICT small-tree-1.stl small-tree-base.stl"
HOME=$PWD/home-$O $CLI --load "$O/project-config.json" --complete-objects --no-binary-gcode --merge --export-gcode $STRICT --output "$O/one-bed/arranged.gcode" small-tree-1.stl small-tree-base.stl 2>&1
echo "exit code: $?"
ls "$O/one-bed"
echo
echo "### all three objects: --load project-config.json --merge --export-gcode $STRICT small-tree-1.stl small-tree-2.stl small-tree-base.stl"
HOME=$PWD/home-$O $CLI --load "$O/project-config.json" --complete-objects --no-binary-gcode --merge --export-gcode $STRICT --output "$O/all/arranged.gcode" small-tree-1.stl small-tree-2.stl small-tree-base.stl 2>&1
echo "exit code: $?"
ls "$O/all"

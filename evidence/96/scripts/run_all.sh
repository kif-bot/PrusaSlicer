#!/bin/sh
# Usage: [STRICT=--fail-on-sequential-collision] run_all.sh BUILD_DIR SIDE   (SIDE = before | after)
# Runs every case and the G-code order check, output without log noise. Expects small-tree-2.3mf
# (the attachment of the upstream issue), geometries.json (resources/data/printer_gantries of the
# tested tree) and the scripts in this directory.
B=$1; S=$2
cd "$(dirname "$0")"
# The objects of the upstream project as STL files, for run_arrange.sh.
python3 -I 3mf_to_stl.py small-tree-2.3mf .
filter() { grep -v -E "DBus|Dbus|coreone_bed|ProjectDirectoryStorage|Invalid Prusa Connect"; }
echo "######## upstream project, as given"
./run_project.sh "$B" "$S" 2>&1 | filter
echo "######## upstream project objects, arranged"
./run_arrange.sh "$B" "$S-arrange" 2>&1 | filter
echo "######## tall box behind a short one"
./run_boxes.sh "$B" "$S-boxes" 2>&1 | filter
echo "######## G-code order check (V4)"
./check_all.sh "$S"

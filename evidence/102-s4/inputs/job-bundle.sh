#!/bin/bash
# job-bundle.sh <build> <out>: the import of the committed config bundle fixture.
set -x
E=$(cd "$(dirname "$0")" && pwd)
cp src/slic3r-shared/test/data/legacy_2_9_7_bundle.ini /tmp/legacy-2.9-bundle.ini
rm -rf "$2"; mkdir -p "$2/bundle"
"$E/run.sh" "$1" "$2/bundle" bundle.py; r=$?
(cd "$2/profile/.config"/* && find configs physical_printer presets/user -type f 2>/dev/null | sort) > "$2/bundle/profile-files.txt"
echo "r=$r"
[ $r = 0 ]

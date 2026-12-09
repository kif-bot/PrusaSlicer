#!/bin/bash
# job.sh <build> <out>: the import, then a restart with the same profile.
set -x
E=$(cd "$(dirname "$0")" && pwd)
rm -rf /tmp/legacy-2.9 && cp -r src/slic3r-shared/test/data/legacy_2_9_7_datadir /tmp/legacy-2.9
rm -rf "$2"; mkdir -p "$2/import" "$2/restart"
"$E/run.sh" "$1" "$2/import" import.py; r1=$?
(cd "$2/profile/.config"/* && find configs physical_printer presets/user -type f | sort) > "$2/import/profile-files.txt"
KEEP_HOME=1 "$E/run.sh" "$1" "$2/restart" restart.py; r2=$?
echo "r1=$r1 r2=$r2"
[ $r1 = 0 ] && [ $r2 = 0 ]

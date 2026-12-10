#!/bin/bash
# job-clean.sh <build> <out>: Import Config of an INI imported without a difference: the
# notification keeps "Show report" and "Save report...".
set -x
E=$(cd "$(dirname "$0")" && pwd)
D=/tmp/legacy-config; mkdir -p $D
sed -e 's/^avoid_crossing_perimeters_max_detour = .*/avoid_crossing_perimeters_max_detour = 0/' \
    -e 's/^filament_load_time = .*/filament_load_time = 0/' \
    -e 's/^filament_unload_time = .*/filament_unload_time = 0/' \
    src/slic3r-shared/test/data/legacy_2_9_7_mk4s_e2e.ini > $D/legacy_clean.ini
rm -rf "$2"; mkdir -p "$2"
"$E/run.sh" "$1" "$2/clean" config.py "Import Config..." $D/legacy_clean.ini; r=$?
echo "r=$r"
[ $r = 0 ]

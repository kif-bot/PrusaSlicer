#!/bin/sh
# Run in the source directory with the build in `build`:
#   sh evidence/467/repro-852/run.sh
# Expected: tolerance = 0.02. Actual (#852): tolerance = 0.0.
D=$(dirname "$0")
build/src/slic3r-app-launcher/slic3r-app-launcher plugin post-process \
    --plugin org.example.defaults.main --plugin-dir "$D/bundles" \
    -o "${TMPDIR:-/tmp}/out-852.gcode" "$D/in.gcode"

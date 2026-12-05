#!/bin/bash
# Runs the new E01 reproducer tests one by one; usage: run-tests.sh BUILD_DIR
B=$1
run() { echo "\$ $*"; "$@" 2>&1 | grep -v "^\s*$" | tail -${TAILN:-12}; echo "exit status: ${PIPESTATUS[0]}"; echo; }
cd "$(dirname "$0")/.."
run $B/src/slic3r-domain/slic3r-domain-tests "Enum rejects an unknown serialized value"
run $B/src/slic3r-domain/slic3r-domain-tests "ConfigValue holding an enum rejects an unknown serialized value"
run $B/src/slic3r-domain/slic3r-domain-tests "Enum vector rejects an unknown serialized value"
for t in "CLI accepts a known enum value of a config option" "CLI rejects an unknown enum value of a config option" "CLI rejects an unknown enum value in a list of a config option" "CLI accepts a float or percentage config option"; do run $B/src/slic3r-app-launcher/slic3r-app-launcher-tests "$t"; done
for c in "float or percentage option" "float or percentage option with garbage" "percentage option" "scale" "plugin key size"; do run $B/src/slic3r-app-launcher/slic3r-app-launcher-tests "CLI rejects a malformed number" -c "$c"; done
run $B/src/slic3r-shared/slic3r-shared-tests "Preset Evaluator skips an unknown enum value of a profile"
run $B/src/slic3r-shared/slic3r-shared-tests "Legacy per filament enum is converted by name for every filament"
for c in "layer height with tool print presets" "layer height without tool print presets"; do run $B/src/slic3r-shared/slic3r-shared-tests "Print and tool print presets can be saved with a custom layer height" -c "$c"; done

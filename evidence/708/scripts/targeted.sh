#!/usr/bin/env bash
# Usage: targeted.sh <build dir> <out dir>
set -u
B=$1; O=$2; mkdir -p "$O"
export SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1
find "$B" -maxdepth 4 -type f -name '*tests*' -perm -u+x | sort > "$O/test-binaries.txt"
fff=$(find "$B" -type f -perm -u+x -name 'fff_print_tests' | head -1)
shared=$(find "$B" -type f -perm -u+x -name 'slic3r-shared-tests' | head -1)
cli=$(find "$B" -type f -perm -u+x -name 'slic3r-app-cli-tests' | head -1)
launcher=$(find "$B" -type f -perm -u+x -name 'slic3r-app-launcher-tests' | head -1)
run() { local n=$1; shift; "$@" > "$O/$n.txt" 2>&1; echo "$n rc=$?" >> "$O/rc.txt"; }
: > "$O/rc.txt"
run fff-findreplace "$fff" "[GCodeFindReplace]"
run shared-slicing "$shared" "Malformed G-code substitutions: slicing reports InvalidGCodeSubstitutions error"
run shared-editor "$shared" "ConfigItemSubstitutions: shows an incomplete substitution"
run cli-substitutions "$cli" "CLI reports invalid G-code substitutions*"
run launcher-empty "$launcher" "CLI reads an empty value of a list option as an empty list"
cat "$O/rc.txt"

#!/usr/bin/env bash
# Runs the tests added in review round 3 and prints one result line per test.
# Usage: run-tests.sh <build-dir>
set -u
build="$1"
shared=$(realpath "$(find "$build" -type f -name slic3r-shared-tests | head -1)")
cli=$(realpath "$(find "$build" -type f -name slic3r-app-cli-tests | head -1)")
run() {
    local bin="$1" name="$2" limit="${3:-600}"
    local out rc
    out=$(cd "$(dirname "$bin")" && timeout "$limit" "$bin" "$name" --reporter compact 2>&1)
    rc=$?
    local summary
    summary=$(printf '%s\n' "$out" | grep -E "^(Passed|Failed|All tests|test cases|No tests ran|Skipped)" | tail -1)
    if [ "$rc" = 124 ]; then summary="did not finish within ${limit} s (killed)"; fi
    printf '%-4s %-80s %s\n' "$rc" "$name" "$summary"
    printf '%s\n' "$out" | grep -E "FAILED|failed:|with expansion|REQUIRE|CHECK" | grep -v "^Passed" | head -6 | sed 's/^/        /'
}
echo "== slic3r-shared-tests"
run "$shared" "OBJ export writes a mesh that can be loaded back"
run "$shared" "OBJ export reports a failure to write into an opened file"
run "$shared" "PresetBundle caching fails without the footprint of the preset folders"
run "$shared" "Result export finalizer writes the G-code"
run "$shared" "Result export finalizer reports a failure to flush the G-code"
run "$shared" "[stl]"
echo "== slic3r-app-cli-tests"
run "$cli" "CLI fails when writing the exported model fails"
run "$cli" "CLI fails when the footprint of the preset cache cannot be calculated"
run "$cli" "CLI saves the configuration"
run "$cli" "CLI fails when the configuration cannot be saved"
run "$cli" "CLI fails when the slicing result cannot be prepared for export" 180

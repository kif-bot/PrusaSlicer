#!/usr/bin/env bash
# variant-r1.sh <variant>: builds the variant, runs the focused tests, then builds the head again.
set -u
v=$1; out=evidence-639/r1/out-$v; mkdir -p "$out"
apply() { ( cd "evidence-639/r1/$1" && find . -type f ) | while read -r f; do cp "evidence-639/r1/$1/$f" "$f"; touch "$f"; done; }
apply "variants/$v"
cmake --build build -j8 > "$out/build.log" 2>&1 || { echo "BUILD FAILED $v"; grep -n "error" "$out/build.log" | head; }
echo "BUILD OK $v"
t=build/src/slic3r-shared/slic3r-shared-tests
( cd "$(dirname "$t")" && ./slic3r-shared-tests "[PhysicalPrinterStorage]" ) > "$out/focused-1.txt" 2>&1; echo "storage rc=$?"; tail -3 "$out/focused-1.txt"
( cd "$(dirname "$t")" && ./slic3r-shared-tests "A migrated physical printer whose file cannot be written is used as migrated" ) > "$out/focused-3.txt" 2>&1; echo "migration rc=$?"; tail -3 "$out/focused-3.txt"
apply current
cmake --build build -j8 > "$out/build-head.log" 2>&1 && echo "BUILD OK head again" || echo "BUILD FAILED head again"
echo '==> Done.'

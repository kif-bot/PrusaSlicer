#!/bin/bash
# E17 S4 head with the reversal commit: the reversal test without the reversal (S4 only), then the head: tags, full ctest.
set -u
ROOT=$PWD; T=$ROOT/e17job/s4b; LOG=$T/logs; B=${BUILD_DIR:-$ROOT/build}
FILL=src/libslic3r/src/libslic3r/Fill/Fill.cpp; TESTS=$B/tests/fff_print/fff_print_tests
mkdir -p "$LOG"; : > "$LOG/summary.txt"; S() { echo "$*" | tee -a "$LOG/summary.txt"; }
cp "$FILL" "$T/Fill.head.cpp"; trap 'cp "$T/Fill.head.cpp" "$FILL"' EXIT
cp "$ROOT/e17job/s4/Fill.master.cpp" "$FILL"
cmake --build "$B" -j8 --target fff_print_tests > "$LOG/build-s4only.log" 2>&1 || { S "s4only build FAILED"; tail -60 "$LOG/build-s4only.log"; exit 1; }
for tag in "[BridgeStartE17]" "[BridgeFirstE17]"; do "$TESTS" "$tag" > "$LOG/s4only-${tag//[\[\]]/}.txt" 2>&1; S "s4only $tag: rc=$? $(tail -3 "$LOG/s4only-${tag//[\[\]]/}.txt" | tr '\n' ' ')"; done
cp "$T/Fill.head.cpp" "$FILL"
cmake --build "$B" -j8 > "$LOG/build-head.log" 2>&1 || { S "head build FAILED"; tail -60 "$LOG/build-head.log"; exit 1; }
S "head build ok"
for tag in "[BridgeStartE17]" "[BridgeFirstE17]" "[Bridging]" "[Fill]" "[Perimeters]" "[Shells]" "[GCode]"; do
  "$TESTS" "$tag" > "$LOG/head-${tag//[\[\]]/}.txt" 2>&1; S "head $tag: rc=$? $(tail -2 "$LOG/head-${tag//[\[\]]/}.txt" | tr '\n' ' ')"; done
(cd "$B" && ctest -j4 --output-on-failure --timeout 1800 > "$LOG/ctest.txt" 2>&1); S "head ctest rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest.txt")"
grep -A30 'The following tests FAILED' "$LOG/ctest.txt" >> "$LOG/summary.txt"
S "==> Done."

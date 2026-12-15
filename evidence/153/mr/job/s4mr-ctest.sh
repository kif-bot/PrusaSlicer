#!/bin/bash
# E17 S4 merge head: full ctest only (the s4mr job was OOM-killed by host memory pressure during ctest).
set -u
ROOT=$PWD; T=$ROOT/e17job/s4mr; LOG=$T/logs; B=${BUILD_DIR:-$ROOT/build}
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
cmake --build "$B" -j8 > "$LOG/build-ctest.log" 2>&1 || { S "ctest-job build FAILED"; exit 1; }
(cd "$B" && ctest -j4 --output-on-failure --timeout 1800 > "$LOG/ctest.txt" 2>&1); rc=$?
S "head ctest rc=$rc $(grep -E 'tests passed|tests failed' "$LOG/ctest.txt")"
grep -A30 'The following tests FAILED' "$LOG/ctest.txt" >> "$LOG/summary.txt"
if [ $rc != 0 ]; then
  (cd "$B" && ctest -j4 --rerun-failed --output-on-failure --timeout 1800 > "$LOG/ctest-rerun.txt" 2>&1)
  S "head ctest rerun-failed rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest-rerun.txt")"; fi
S "==> Done."

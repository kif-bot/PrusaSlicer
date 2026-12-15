#!/bin/bash
# E17 S4 merge head: the two ctest suites that host memory pressure (OOM) stopped twice, run one at a time.
set -u
ROOT=$PWD; T=$ROOT/e17job/s4mr; LOG=$T/logs; B=${BUILD_DIR:-$ROOT/build}
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
(cd "$B" && ctest -j1 -R '^(slic3r-app-cli-tests|slic3r-shared-tests)$' --output-on-failure --timeout 1800 > "$LOG/ctest2.txt" 2>&1); rc=$?
S "head ctest (cli, shared; -j1) rc=$rc $(grep -E 'tests passed|tests failed' "$LOG/ctest2.txt")"
S "==> Done."

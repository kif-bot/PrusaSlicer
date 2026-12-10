#!/usr/bin/env bash
# Round 1: targeted checks, then the full test suite.
set -u
bash evidence-703/r1b.sh
export SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1
ctest --test-dir build-prusaslicer3-u26 -j4 --output-on-failure > evidence-703/r1/tests/ctest-full.txt 2>&1; echo CTEST=$?
grep -E "tests passed|tests failed|\(Failed\)|\(SEGFAULT\)|Timeout|Not Run" evidence-703/r1/tests/ctest-full.txt | head -30

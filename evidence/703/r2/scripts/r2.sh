#!/usr/bin/env bash
# Round 2: build, targeted tests, the round 1 CLI cases, the full test suite.
set -u
B=build-prusaslicer3-u26
T=evidence-703/r2/tests
while read f; do [ -e "$f" ] && touch "$f"; done < evidence-703/touch.txt
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" > cfg-r2.log 2>&1; echo CFG=$?
cmake --build $B -j${IH_JOBS:-3} > build-r2.log 2>&1; echo BUILD_EXIT=$?; grep -m8 -A8 "error:" build-r2.log
mkdir -p $T evidence-703/r2/after/cli
timeout 1800 $B/tests/fff_print/fff_print_tests "[ConfigValidation]" > $T/fff-config-validation.txt 2>&1; echo FFF=$?; grep -A12 "FAILED" $T/fff-config-validation.txt | head -60; tail -3 $T/fff-config-validation.txt
timeout 1800 $B/src/slic3r-app-cli/slic3r-app-cli-tests "[config_validation]" > $T/cli-config-validation.txt 2>&1; echo CLI=$?; tail -3 $T/cli-config-validation.txt
timeout 1800 $B/src/slic3r-shared/slic3r-shared-tests "[ConfigValidation]" -s > $T/shared-config-validation.txt 2>&1; echo SHARED=$?; grep -B1 -A3 "checked_\|FAILED" $T/shared-config-validation.txt | head -40; tail -3 $T/shared-config-validation.txt
$B/src/slic3r-domain/slic3r-domain-tests > $T/domain.txt 2>&1; echo DOMAIN=$?; tail -2 $T/domain.txt
bash evidence-703/repro-r1.sh $B/src/slic3r-app-launcher/slic3r-app-launcher evidence-703/r2/after/cli > /dev/null 2>&1; grep -E "^==|exit code" evidence-703/r2/after/cli/summary.txt
export SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1
ctest --test-dir $B -j${IH_JOBS:-3} --output-on-failure > $T/ctest-full.txt 2>&1; echo CTEST=$?
grep -E "tests passed|tests failed|\(Failed\)|\(SEGFAULT\)|Timeout|Not Run" $T/ctest-full.txt | head -30

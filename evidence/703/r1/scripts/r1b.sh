#!/usr/bin/env bash
# Round 1: build, targeted tests, CLI reproductions.
set -u
B=build-prusaslicer3-u26
while read f; do [ -e "$f" ] && touch "$f"; done < evidence-703/touch.txt
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" > cfg-r1.log 2>&1; echo CFG=$?
cmake --build $B -j6 > build-r1.log 2>&1; echo BUILD_EXIT=$?; grep -m8 -A8 "error:" build-r1.log
mkdir -p evidence-703/r1/tests
$B/tests/fff_print/fff_print_tests "[ConfigValidation]" > evidence-703/r1/tests/fff-config-validation.txt 2>&1; echo FFF=$?; tail -3 evidence-703/r1/tests/fff-config-validation.txt
$B/src/slic3r-app-cli/slic3r-app-cli-tests "[config_validation]" > evidence-703/r1/tests/cli-config-validation.txt 2>&1; echo CLI=$?; tail -3 evidence-703/r1/tests/cli-config-validation.txt
$B/src/slic3r-shared/slic3r-shared-tests "[ConfigValidation]" -s > evidence-703/r1/tests/shared-config-validation.txt 2>&1; echo SHARED=$?; grep -B1 -A3 "checked_\|FAILED" evidence-703/r1/tests/shared-config-validation.txt | head -60; tail -3 evidence-703/r1/tests/shared-config-validation.txt
$B/src/slic3r-domain/slic3r-domain-tests > evidence-703/r1/tests/domain.txt 2>&1; echo DOMAIN=$?; tail -2 evidence-703/r1/tests/domain.txt
bash evidence-703/repro-r1.sh $B/src/slic3r-app-launcher/slic3r-app-launcher evidence-703/r1/after/cli > /dev/null 2>&1; grep -vE "^; " evidence-703/r1/after/cli/summary.txt
rm -rf evidence-703/r1/after/r0-cases; bash evidence-703/repro.sh $B/src/slic3r-app-launcher/slic3r-app-launcher evidence-703/r1/after/r0-cases > /dev/null 2>&1; grep -E "^==|exit code" evidence-703/r1/after/r0-cases/summary.txt

#!/usr/bin/env bash
# Round 1 on master: the new cases with the master error codes, and the CLI reproductions.
set -u
B=build-prusaslicer3-u26
cp evidence-703/test_config_validation_base.cpp tests/fff_print/test_config_validation.cpp
grep -q test_config_validation.cpp tests/fff_print/CMakeLists.txt || sed -i "s/\ttest_print.cpp/\ttest_print.cpp\n\ttest_config_validation.cpp/" tests/fff_print/CMakeLists.txt
cp evidence-703/ConfigValidationSlicingTests_head.cpp src/slic3r-shared/test/Slic3r/Biz/Slicing/ConfigValidationSlicingTests.cpp
grep -q ConfigValidationSlicingTests.cpp src/slic3r-shared/CMakeLists.txt || sed -i "s|^\(\s*\)test/Slic3r/Biz/Slicing/PostProcessTests.cpp|&\n\1test/Slic3r/Biz/Slicing/ConfigValidationSlicingTests.cpp|" src/slic3r-shared/CMakeLists.txt
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" > cfg.log 2>&1; echo CFG=$?
cmake --build $B -j${IH_JOBS:-8} --target fff_print_tests slic3r-app-launcher slic3r-shared-tests > build-base.log 2>&1; echo BUILD=$?; grep -m5 -A6 "error:" build-base.log
mkdir -p evidence-703/r1/before-master/cli
$B/tests/fff_print/fff_print_tests "Round 1: the validation rejects these values" > evidence-703/r1/before-master/fff-round1.txt 2>&1; echo FFF=$?; tail -4 evidence-703/r1/before-master/fff-round1.txt
for t in "A failure of the print update is published as invalid data" "A failure of the slicing thread that is not a slicing error is published as a slicing error" "An invalid support width with organic supports is invalid data"; do
  f="evidence-703/r1/before-master/shared-$(echo "$t" | tr ' ' '-' | cut -c1-40).txt"
  timeout 120 $B/src/slic3r-shared/slic3r-shared-tests "$t" > "$f" 2>&1; echo "SHARED[$t]=$?" | tee -a "$f"; tail -4 "$f"
done
bash evidence-703/repro-r1.sh $B/src/slic3r-app-launcher/slic3r-app-launcher evidence-703/r1/before-master/cli > /dev/null 2>&1; grep -vE "^; " evidence-703/r1/before-master/cli/summary.txt

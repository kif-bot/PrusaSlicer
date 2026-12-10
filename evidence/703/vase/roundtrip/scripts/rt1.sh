#!/bin/bash
# Round 2 (save path): build the head, focused tests, round trip, full ctest; then the old-head
# variant (the two writers back on build_print_config()) for the fail-on-old-head evidence.
set -o pipefail
B=build-prusaslicer3-u26; SHA=$(cat ev703/HEAD_SHA); O=$PWD/out703/save-$SHA
mkdir -p $O
bash ev703/build.sh 8 || exit 1
T=$O/tests.txt; : > $T
run() { echo "### $*" >> $T; timeout 1800 "$@" >> $T 2>&1; echo "### exit $?" >> $T; }
focused() {
run $B/src/slic3r-domain/slic3r-domain-tests "[FDMConfig]"
run $B/tests/fff_print/fff_print_tests "[SpiralVase]"
run $B/src/slic3r-app-cli/slic3r-app-cli-tests "CLI slices spiral vase of a configuration file in vase mode"
run $B/src/slic3r-app-cli/slic3r-app-cli-tests "CLI saves the vase mode of a PrusaSlicer 2.x configuration as the vase mode layer"
run $B/src/slic3r-app-cli/slic3r-app-cli-tests "[legacy_config]"
run $B/src/slic3r-shared/slic3r-shared-tests "Legacy spiral_vase is converted to the vase mode layer"
run $B/src/slic3r-shared/slic3r-shared-tests "[3mf]"
}
focused
grep "^###\|test cases\|assertions\|FAILED" $T
bash ev703/rt/rt.sh $B/src/slic3r-app-launcher/slic3r-app-launcher src/slic3r-shared/test/data/legacy_2_9_7_mk4s_full.ini $O/rt
grep -E "^###|^== |IDENTICAL|DIFFER|print_settings|vase_mode =" $O/rt/summary.txt | cut -c1-200
echo "head $SHA" > $O/ctest.txt
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir $B -j4 --output-on-failure >> $O/ctest.txt 2>&1; echo "ctest exit $?"
grep -E "tests passed|tests failed|Total Test|\*\*\*Failed" $O/ctest.txt | head
echo "==> head done"
# Old-head variant: the configuration file and the 3MF writer save build_print_config() again.
V=$O/old-head-variant; mkdir -p $V
for f in src/slic3r-shared/src/Slic3r/Biz/Config/ConfigFile.cpp src/slic3r-shared/src/Slic3r/Biz/Format/3mf/PrusaFile.cpp; do
  cp $f $f.head; sed -i 's/build_saved_config()/build_print_config()/' $f; done
grep -n "build_print_config()" src/slic3r-shared/src/Slic3r/Biz/Config/ConfigFile.cpp src/slic3r-shared/src/Slic3r/Biz/Format/3mf/PrusaFile.cpp > $V/variant.txt
bash ev703/build.sh 8 || exit 3
T=$V/tests.txt; : > $T
focused
grep "^###\|test cases\|assertions\|FAILED" $T
for f in src/slic3r-shared/src/Slic3r/Biz/Config/ConfigFile.cpp src/slic3r-shared/src/Slic3r/Biz/Format/3mf/PrusaFile.cpp; do mv $f.head $f; touch $f; done
bash ev703/build.sh 8 || exit 4
echo "==> Done save"

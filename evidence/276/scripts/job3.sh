#!/bin/bash
# #276, third job: the reworked test (c8039d3e26 + fix 706a071f73). Tests on the fix, ctest, then the tests on master
# (fix patch reversed, test binary only), then the fix again (launcher must equal the one of job 2).
set -u
cd "$(dirname "$0")/.."
B=build
D=$B/src/slic3r-app-launcher
T=$B/tests/fff_print/fff_print_tests
LOG=e276/logs-job3; rm -rf $LOG; mkdir -p $LOG
S() { echo "$*" | tee -a $LOG/summary.txt; }
md5sum -c --quiet e276/fix.md5 > $LOG/md5-start.txt 2>&1; S "tree is 10dbc45fb8: rc=$?"
git apply e276/to-v3.patch > $LOG/apply.txt 2>&1; rc=$?; S "patch to 706a071f73 rc=$rc"
[ $rc -ne 0 ] && { S "all done (patch)"; exit 1; }
md5sum -c --quiet e276/v3.md5 > $LOG/md5-v3.txt 2>&1; S "tree is 706a071f73: rc=$?"
cmake --build $B -j8 -- -k 0 > $LOG/build-fix.log 2>&1; rc=$?; S "build fix rc=$rc"
[ $rc -ne 0 ] && { S "all done (build fix)"; exit 1; }
cmp -s $D/slic3r-app-launcher $D/slic3r-app-launcher.h276; S "launcher equals job 2 fix launcher: $?"
$T "[VirtualExtruder]" > $LOG/ve-fix.log 2>&1; S "[VirtualExtruder] on fix rc=$? $(grep -E 'test cases|All tests' $LOG/ve-fix.log | tail -1)"
$T "[Multi]" > $LOG/multi-fix.log 2>&1; S "[Multi] on fix rc=$? $(grep -E 'test cases|All tests' $LOG/multi-fix.log | tail -1)"
DN=$(( 300 + RANDOM % 500 )); Xvfb :$DN -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 2
DISPLAY=:$DN LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest fix rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID
git apply -R e276/fix-v3.patch > $LOG/apply-r.txt 2>&1; S "fix reversed rc=$?"
cmake --build $B -j8 --target fff_print_tests -- -k 0 > $LOG/build-master.log 2>&1; rc=$?; S "build tests on master rc=$rc"
$T "[VirtualExtruder]" > $LOG/ve-master.log 2>&1; S "[VirtualExtruder] on master rc=$? $(grep -E 'test cases|All tests' $LOG/ve-master.log | tail -1)"
git apply e276/fix-v3.patch > $LOG/apply-again.txt 2>&1; S "fix applied again rc=$?"
md5sum -c --quiet e276/v3.md5 > $LOG/md5-end.txt 2>&1; S "tree is 706a071f73 again: rc=$?"
cmake --build $B -j8 -- -k 0 > $LOG/build-fix-again.log 2>&1; S "build fix again rc=$?"
cmp -s $D/slic3r-app-launcher $D/slic3r-app-launcher.h276; S "launcher equals job 2 fix launcher: $?"
S "all done"

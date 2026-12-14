#!/bin/bash
# #276, fourth job: the wall support of #148 also for the area of a virtual extruder (head of the local branch).
# Build, tests, ctest, corpus with the new launcher, compare with master and with the previous fix.
set -u
cd "$(dirname "$0")/.."
B=build
D=$B/src/slic3r-app-launcher
T=$B/tests/fff_print/fff_print_tests
LOG=e276/logs-job4; rm -rf $LOG; mkdir -p $LOG
S() { echo "$*" | tee -a $LOG/summary.txt; }
md5sum -c --quiet e276/v3.md5 > $LOG/md5-start.txt 2>&1; S "tree is 706a071f73: rc=$?"
git apply e276/to-v4.patch > $LOG/apply.txt 2>&1; rc=$?; S "patch rc=$rc"
[ $rc -ne 0 ] && { S "all done (patch)"; exit 1; }
md5sum -c --quiet e276/v4.md5 > $LOG/md5-v4.txt 2>&1; S "tree is the new head: rc=$?"
cmake --build $B -j8 -- -k 0 > $LOG/build.log 2>&1; rc=$?; S "build rc=$rc"
[ $rc -ne 0 ] && { S "all done (build)"; exit 1; }
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.h276b
$T "[VirtualExtruder]" > $LOG/ve.log 2>&1; S "[VirtualExtruder] rc=$? $(grep -E 'test cases|All tests' $LOG/ve.log | tail -1)"
$T "[Multi]" > $LOG/multi.log 2>&1; S "[Multi] rc=$? $(grep -E 'test cases|All tests' $LOG/multi.log | tail -1)"
DN=$(( 300 + RANDOM % 500 )); Xvfb :$DN -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 2
DISPLAY=:$DN LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID
rm -rf e276/c-fix2
bash e276/corpus.sh $D/slic3r-app-launcher.h276b e276/c-fix2 > $LOG/corpus.log 2>&1
S "c-fix2 rc=0 $(grep -c 'rc=0' e276/c-fix2/runs.txt), other $(grep -v 'all done' e276/c-fix2/runs.txt | grep -vc 'rc=0')"
python3 -B e276/scripts/compare.py e276/c-master/g e276/c-fix2/g > $LOG/compare-master.md 2>&1; S "compare master rc=$?"
python3 -B e276/scripts/compare.py e276/c-fix/g e276/c-fix2/g > $LOG/compare-fix.md 2>&1; S "compare previous fix rc=$?"
S "all done"

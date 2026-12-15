#!/bin/bash
# #276, sixth job, also the merge-request build: master 40fb171eca (with #923, #962, #976) and the three commits
# rebased on it (head e63e191228). Incremental from the build tree of job 5 (4cdeece55d): master first, its launcher
# and corpus; then the patch, build, [VirtualExtruder], [Multi], ctest, the corpus of the head.
set -u
cd "$(dirname "$0")/.."
B=build
D=$B/src/slic3r-app-launcher
T=$B/tests/fff_print/fff_print_tests
LOG=e276/logs-job6; rm -rf $LOG; mkdir -p $LOG
S() { echo "$*" | tee -a $LOG/summary.txt; }
find . -path ./build -prune -o -path ./e276 -prune -o -type f -exec touch -d 2026-12-01 {} +
xargs -d '\n' rm -f < e276/v6-deleted.txt
xargs -d '\n' touch < e276/v6-master-changed.txt
md5sum -c --quiet e276/m6.md5 > $LOG/md5-master.txt 2>&1; S "tree is 40fb171eca: rc=$?"
cmake $B > $LOG/configure.log 2>&1; S "configure rc=$?"
cmake --build $B -j8 -- -k 0 > $LOG/build-master.log 2>&1; rc=$?; S "build master rc=$rc"
[ $rc -ne 0 ] && { grep -m20 -B2 -A8 'error' $LOG/build-master.log > $LOG/build-errors.txt; S "all done (build master)"; exit 1; }
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.m40
rm -rf e276/c-master2
bash e276/corpus.sh $D/slic3r-app-launcher.m40 e276/c-master2 > $LOG/corpus-master.log 2>&1
S "c-master2 rc=0 $(grep -c 'rc=0' e276/c-master2/runs.txt), other $(grep -v 'all done' e276/c-master2/runs.txt | grep -vc 'rc=0')"
git apply e276/to-v6.patch > $LOG/apply.txt 2>&1; rc=$?; S "patch rc=$rc"
[ $rc -ne 0 ] && { S "all done (patch)"; exit 1; }
md5sum -c --quiet e276/v6.md5 > $LOG/md5-v6.txt 2>&1; S "tree is e63e191228: rc=$?"
cmake --build $B -j8 -- -k 0 > $LOG/build.log 2>&1; rc=$?; S "build head rc=$rc"
[ $rc -ne 0 ] && { grep -m20 -B2 -A8 'error' $LOG/build.log > $LOG/build-errors.txt; S "all done (build head)"; exit 1; }
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.h276d
$T "[VirtualExtruder]" > $LOG/ve.log 2>&1; S "[VirtualExtruder] rc=$? $(grep -E 'test cases|All tests' $LOG/ve.log | tail -1)"
$T "[Multi]" > $LOG/multi.log 2>&1; S "[Multi] rc=$? $(grep -E 'test cases|All tests' $LOG/multi.log | tail -1)"
DN=$(( 300 + RANDOM % 500 )); Xvfb :$DN -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 2
DISPLAY=:$DN LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID
rm -rf e276/c-fix4
bash e276/corpus.sh $D/slic3r-app-launcher.h276d e276/c-fix4 > $LOG/corpus.log 2>&1
S "c-fix4 rc=0 $(grep -c 'rc=0' e276/c-fix4/runs.txt), other $(grep -v 'all done' e276/c-fix4/runs.txt | grep -vc 'rc=0')"
S "all done"

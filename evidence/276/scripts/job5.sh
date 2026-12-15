#!/bin/bash
# #276, fifth job: the three commits rebased on master 13bca4a641 (head 4cdeece55d). Incremental build from the #284 tree,
# [VirtualExtruder], [Multi], ctest, and the corpus again, compared with the previous head and with master.
set -u
cd "$(dirname "$0")/.."
B=build
D=$B/src/slic3r-app-launcher
T=$B/tests/fff_print/fff_print_tests
LOG=e276/logs-job5; rm -rf $LOG; mkdir -p $LOG
S() { echo "$*" | tee -a $LOG/summary.txt; }
# The workdir expired; the source of 4cdeece55d is synced again. All sources get an old time, the files changed
# since the build tree (6f11c30b42) a new one, so the build stays incremental.
find . -path ./build -prune -o -path ./e276 -prune -o -type f -exec touch -d 2026-12-01 {} +
xargs touch < e276/v5-changed.txt
md5sum -c --quiet e276/v5.md5 > $LOG/md5-v5.txt 2>&1; S "tree is 4cdeece55d: rc=$?"
cmake --build $B -j8 -- -k 0 > $LOG/build.log 2>&1; rc=$?; S "build rc=$rc"
[ $rc -ne 0 ] && { grep -m20 -B2 -A8 'error' $LOG/build.log > $LOG/build-errors.txt; S "all done (build)"; exit 1; }
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.h276c
$T "[VirtualExtruder]" > $LOG/ve.log 2>&1; S "[VirtualExtruder] rc=$? $(grep -E 'test cases|All tests' $LOG/ve.log | tail -1)"
$T "[Multi]" > $LOG/multi.log 2>&1; S "[Multi] rc=$? $(grep -E 'test cases|All tests' $LOG/multi.log | tail -1)"
DN=$(( 300 + RANDOM % 500 )); Xvfb :$DN -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 2
DISPLAY=:$DN LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID
rm -rf e276/c-fix3
bash e276/corpus.sh $D/slic3r-app-launcher.h276c e276/c-fix3 > $LOG/corpus.log 2>&1
S "c-fix3 rc=0 $(grep -c 'rc=0' e276/c-fix3/runs.txt), other $(grep -v 'all done' e276/c-fix3/runs.txt | grep -vc 'rc=0')"
S "all done"

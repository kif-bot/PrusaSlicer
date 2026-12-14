#!/bin/bash
# #276: build master 3eb457e631 with the new tests (they must fail), then the fix; tests, ctest, corpus master vs fix,
# unsupported extrusion (air.py), slicing time and peak RSS on the INDX 8T painted model.
set -u
cd "$(dirname "$0")/.."
B=build
D=$B/src/slic3r-app-launcher
T=$B/tests/fff_print/fff_print_tests
LOG=e276/logs-job2; rm -rf $LOG; mkdir -p $LOG
S() { echo "$*" | tee -a $LOG/summary.txt; }
md5sum -c --quiet e276/test.md5 > $LOG/md5-start.txt 2>&1; S "tree is d6c33f3239 (first test commit): rc=$?"
git apply --check e276/to-test2.patch > $LOG/apply-test-check.txt 2>&1; rc=$?; S "patch to fixed tests check rc=$rc"
[ $rc -ne 0 ] && { S "all done (patch)"; exit 1; }
git apply e276/to-test2.patch; S "patch to fixed tests rc=$?"
md5sum -c --quiet e276/test2.md5 > $LOG/md5-test.txt 2>&1; S "tree is 585961a432 (master 3eb457e631 + tests): rc=$?"
cmake --build $B -j8 -- -k 0 > $LOG/build-master.log 2>&1; rc=$?; S "build master+tests rc=$rc"
[ $rc -ne 0 ] && { cmake --build $B -j4 > $LOG/build-master-retry.log 2>&1; rc=$?; S "build master+tests retry -j4 rc=$rc"; }
[ $rc -ne 0 ] && { S "all done (build master)"; exit 1; }
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.m276
$T "[VirtualExtruder]" > $LOG/ve-master.log 2>&1; S "[VirtualExtruder] on master rc=$? $(grep -E 'test cases|All tests' $LOG/ve-master.log | tail -1)"
git apply --check e276/to-fix.patch > $LOG/apply-fix-check.txt 2>&1; rc=$?; S "patch fix check rc=$rc"
[ $rc -ne 0 ] && { S "all done (patch fix)"; exit 1; }
git apply e276/to-fix.patch; S "patch fix rc=$?"
md5sum -c --quiet e276/fix.md5 > $LOG/md5-fix.txt 2>&1; S "tree is the fix 10dbc45fb8: rc=$?"
cmake --build $B -j8 -- -k 0 > $LOG/build-fix.log 2>&1; rc=$?; S "build fix rc=$rc"
[ $rc -ne 0 ] && { cmake --build $B -j4 > $LOG/build-fix-retry.log 2>&1; rc=$?; S "build fix retry -j4 rc=$rc"; }
[ $rc -ne 0 ] && { S "all done (build fix)"; exit 1; }
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.h276
md5sum $D/slic3r-app-launcher.m276 $D/slic3r-app-launcher.h276 | sed 's###' > $LOG/launchers.md5
$T "[VirtualExtruder]" > $LOG/ve-fix.log 2>&1; S "[VirtualExtruder] on fix rc=$? $(grep -E 'test cases|All tests' $LOG/ve-fix.log | tail -1)"
$T "[Multi]" > $LOG/multi-fix.log 2>&1; S "[Multi] on fix rc=$? $(grep -E 'test cases|All tests' $LOG/multi-fix.log | tail -1)"
DN=$(( 300 + RANDOM % 500 )); Xvfb :$DN -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 2
DISPLAY=:$DN LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest fix rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID
rm -rf e276/c-master e276/c-fix
bash e276/corpus.sh $D/slic3r-app-launcher.m276 e276/c-master > $LOG/corpus-master.log 2>&1
bash e276/corpus.sh $D/slic3r-app-launcher.h276 e276/c-fix > $LOG/corpus-fix.log 2>&1
for c in c-master c-fix; do S "$c rc=0 $(grep -c 'rc=0' e276/$c/runs.txt), other $(grep -v 'all done' e276/$c/runs.txt | grep -vc 'rc=0')"; done
python3 -B e276/scripts/compare.py e276/c-master/g e276/c-fix/g > $LOG/compare.md 2>&1; S "compare rc=$?"
python3 -B e276/scripts/air.py e276/c-master/g/proj-*.gcode e276/c-master/g/xl-box40.gcode > $LOG/air-master.md 2>&1; S "air master rc=$?"
python3 -B e276/scripts/air.py e276/c-fix/g/proj-*.gcode e276/c-fix/g/xl-box40.gcode > $LOG/air-fix.md 2>&1; S "air fix rc=$?"
# Slicing time and peak RSS, INDX 8T painted and modifier models, 10 runs each, master and fix interleaved.
P=e276/perf; rm -rf $P; mkdir -p $P/g $P/l; export HOME=$PWD/$P/home; mkdir -p $HOME
for i in $(seq 1 10); do
  for n in indx-side-ve indx-both-ve indx-mod-ve indx-side-2; do
    for v in m276 h276; do
      python3 -B e276/scripts/memrun.py $P/l/$n-$v-$i.mem 600 -- $D/slic3r-app-launcher.$v --export-gcode --binary-gcode=0 e276/proj/$n.3mf --output $P/g/$n-$v.gcode > $P/l/$n-$v-$i.log 2>&1
      echo "$n $v $i rc=$? $(sed -n '2,4p' $P/l/$n-$v-$i.mem | tr '\n' ' ')" >> $P/runs.txt
    done
  done
done
S "perf runs rc=0 $(grep -c 'rc=0' $P/runs.txt) of $(wc -l < $P/runs.txt)"
S "all done"

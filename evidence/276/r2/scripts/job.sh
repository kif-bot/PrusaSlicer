#!/bin/bash
# #276 review round 2: head b87878638a (three commits on top of c9a91be297) on master 40fb171eca.
# Incremental from the build tree of job 6 (e63e191228 = c9a91be297). Stage 1 head: build, the virtual extruder tests
# one by one, [Multi], ctest, the corpus, the r2 cases and the region growth. Then the test failure matrix: without
# the fuzzy skin fix, without commit 3 (PrintObject.cpp), master with the tests of the head.
set -u
cd "$(dirname "$0")/../.."
B=build
D=$B/src/slic3r-app-launcher
T=$B/tests/fff_print/fff_print_tests
R=e276/r2
LOG=$R/logs; rm -rf $LOG; mkdir -p $LOG
S() { echo "$*" | tee -a $LOG/summary.txt; }
tests() {  # <label>: every test of tests.txt on its own
  while IFS= read -r name; do
    $T "$name" > "$LOG/test-$1-$(echo "$name" | tr -c 'A-Za-z0-9' '_' | cut -c1-60).log" 2>&1
    S "  $1 rc=$? $name"
  done < $R/tests.txt
}
build() {  # <label>
  cmake --build $B -j8 -- -k 0 > $LOG/build-$1.log 2>&1; local rc=$?; S "build $1 rc=$rc"
  [ $rc -ne 0 ] && { grep -m20 -B2 -A8 'error' $LOG/build-$1.log > $LOG/build-errors-$1.txt; S "all done (build $1)"; exit 1; }
}
cases() {  # <launcher> <out dir>: the r2 projects, each under a 8 GB resident set limit
  mkdir -p $2/g $2/l; : > $2/runs.txt
  for p in $R/proj/*.3mf; do n=$(basename $p .3mf)
    python3 -B e276/scripts/memrun.py $2/l/$n.mem 600 --kill-above 8000000 -- $1 --export-gcode --binary-gcode=0 $p --output $2/g/$n.gcode > $2/l/$n.log 2>&1
    echo "$n rc=$? $(sed -n '2,4p' $2/l/$n.mem | tr '\n' ' ')" >> $2/runs.txt
  done
}
growth() {  # <launcher> <out dir>: the growth project 3 times
  mkdir -p $2; : > $2/runs.txt
  for i in 1 2 3; do
    python3 -B e276/scripts/memrun.py $2/run$i.mem 900 --kill-above 8000000 -- $1 --export-gcode --binary-gcode=0 $R/growth.3mf --output $2/growth.gcode > $2/run$i.log 2>&1
    echo "run$i rc=$? $(sed -n '2,4p' $2/run$i.mem | tr '\n' ' ') regions $(grep -c '^; external perimeters extrusion width' $2/growth.gcode)" >> $2/runs.txt
  done
}
# Stage 1: the head.
find . -path ./build -prune -o -path ./e276 -prune -o -type f -exec touch -d 2026-12-01 {} +
xargs -d '\n' touch < $R/changed.txt
md5sum -c --quiet $R/head.md5 > $LOG/md5-head.txt 2>&1; S "tree is b87878638a: rc=$?"
build head
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.h276e
tests head
$T "[Multi]" > $LOG/multi.log 2>&1; S "[Multi] rc=$? $(grep -E 'test cases|All tests' $LOG/multi.log | tail -1)"
$T "[VirtualExtruder]" > $LOG/ve.log 2>&1; S "[VirtualExtruder] rc=$? $(grep -E 'test cases|All tests' $LOG/ve.log | tail -1)"
DN=$(( 300 + RANDOM % 500 )); Xvfb :$DN -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 2
DISPLAY=:$DN LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID
rm -rf $R/c-head $R/x-head $R/x-master $R/x-prev $R/growth-head $R/growth-master
bash e276/corpus.sh $D/slic3r-app-launcher.h276e $R/c-head > $LOG/corpus.log 2>&1
S "c-head rc=0 $(grep -c 'rc=0' $R/c-head/runs.txt), other $(grep -v 'all done' $R/c-head/runs.txt | grep -vc 'rc=0')"
cases $D/slic3r-app-launcher.h276e $R/x-head; S "x-head rc=0 $(grep -c 'rc=0' $R/x-head/runs.txt) of $(grep -c . $R/x-head/runs.txt)"
if [ -x $D/slic3r-app-launcher.m40 ]; then
  cases $D/slic3r-app-launcher.m40 $R/x-master; S "x-master rc=0 $(grep -c 'rc=0' $R/x-master/runs.txt) of $(grep -c . $R/x-master/runs.txt)"
  growth $D/slic3r-app-launcher.m40 $R/growth-master; S "growth master: $(cat $R/growth-master/runs.txt | tr '\n' ';')"
else S "no master launcher"; fi
[ -x $D/slic3r-app-launcher.h276d ] && { cases $D/slic3r-app-launcher.h276d $R/x-prev; S "x-prev rc=0 $(grep -c 'rc=0' $R/x-prev/runs.txt) of $(grep -c . $R/x-prev/runs.txt)"; }
growth $D/slic3r-app-launcher.h276e $R/growth-head; S "growth head: $(cat $R/growth-head/runs.txt | tr '\n' ';')"
# Stage 2: without the fuzzy skin fix.
git apply $R/p-nofuzzy.patch > $LOG/apply-nofuzzy.txt 2>&1; S "apply without fuzzy fix rc=$?"
build nofuzzy; tests nofuzzy
git apply -R $R/p-nofuzzy.patch >> $LOG/apply-nofuzzy.txt 2>&1; S "restore fuzzy fix rc=$?"
# Stage 3: without commit 3.
git apply $R/p-nocommit3.patch > $LOG/apply-nocommit3.txt 2>&1; S "apply without commit 3 rc=$?"
build nocommit3; tests nocommit3
git apply -R $R/p-nocommit3.patch >> $LOG/apply-nocommit3.txt 2>&1; S "restore commit 3 rc=$?"
# Stage 4: master 40fb171eca with the tests of the head (the build tree stays there).
git apply $R/p-master.patch > $LOG/apply-master.txt 2>&1; S "apply master rc=$?"
build master; tests master
S "all done"

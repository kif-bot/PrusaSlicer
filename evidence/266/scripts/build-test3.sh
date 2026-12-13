#!/bin/bash
# Builds and tests of the #266 PR, one build tree in the named cache:
#  head   (the PR head): whole build, new tests, [CancelObject], whole ctest, launcher for the corpus;
#  nits   (first commit, #267 review nits only): the R2-3 test and [CancelObject], launcher for the corpus;
#  nodrop (nits without dropping the pending move on a reported position): the R2-3 test, expected to fail;
#  master (base): the #266 test with the master GCode.cpp/.hpp, expected to fail; launcher for the corpus.
set -u
cd "$(dirname "$0")/.."
B=build; LIB=src/libslic3r/src/libslic3r; TF=tests/fff_print/test_cancel_object.cpp
LOG=e266/logs3; mkdir -p $LOG e266/bin
T=$B/tests/fff_print/fff_print_tests
T266="Sequential print runs the between objects G-code before the travel to the next object"
T267="A layer G-code which reports the position it moves to drops the pending layer change"
S() { echo "$*" | tee -a $LOG/summary.txt; }
: > $LOG/summary.txt
run() { # run <variant> <name> <test spec...>
  local v=$1 n=$2; shift 2
  $T "$@" > $LOG/$n-$v.log 2>&1; S "$n $v rc=$? $(grep -E 'test cases|All tests' $LOG/$n-$v.log | tail -1)"
}
swap() { cp e266/$1-src/GCode.cpp e266/$1-src/GCode.hpp $LIB/; touch $LIB/GCode.cpp $LIB/GCode.hpp
  if [ -f e266/$1-src/test_cancel_object.cpp ]; then cp e266/$1-src/test_cancel_object.cpp $TF; touch $TF; fi; }
if [ ! -f $B/build.ninja ]; then
  cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS" \
    -DCMAKE_JOB_POOLS=link=2 -DCMAKE_JOB_POOL_LINK=link > $LOG/configure.log 2>&1; S "configure rc=$?"
fi
swap head
cmake --build $B -j8 > $LOG/build-head.log 2>&1; S "build head rc=$?"
cp $B/src/slic3r-app-launcher/slic3r-app-launcher e266/bin/launcher.head
run head t266 "$T266"
run head t267 "$T267"
run head cancel "[CancelObject]"
Xvfb :87 -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
export DISPLAY=:87 LIBGL_ALWAYS_SOFTWARE=1
ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest head rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID; unset DISPLAY
swap nits
cmake --build $B -j8 --target fff_print_tests slic3r-app-launcher > $LOG/build-nits.log 2>&1; S "build nits rc=$?"
cp $B/src/slic3r-app-launcher/slic3r-app-launcher e266/bin/launcher.nits
run nits t267 "$T267"
run nits cancel "[CancelObject]"
swap nodrop
cmake --build $B -j8 --target fff_print_tests > $LOG/build-nodrop.log 2>&1; S "build nodrop rc=$?"
run nodrop t267 "$T267"
swap master; cp e266/head-src/test_cancel_object.cpp $TF; touch $TF
cmake --build $B -j8 --target fff_print_tests slic3r-app-launcher > $LOG/build-master.log 2>&1; S "build master rc=$?"
cp $B/src/slic3r-app-launcher/slic3r-app-launcher e266/bin/launcher.master
run master t266 "$T266"
for s in "The G-code runs after the clearing lift, before the travel" "The travel to the next object returns to the clearing height first" "The next object starts at its first point" "The first layer temperatures are set before the travel"; do
  $T "$T266" -c "$s" > "$LOG/section-master-$s.log" 2>&1; S "section [$s] master rc=$? $(grep -E 'test cases|All tests' "$LOG/section-master-$s.log" | tail -1)"
done
run master t267 "$T267"
swap head
echo all done

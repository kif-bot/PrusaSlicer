#!/bin/bash
# Run from the workdir root inside the build env after the head build. Head tests, shots and
# ctest; then the base sources with the base variants of the tests; then the head again.
set -u
E=evidence-906; B=build; O=$E/out; FILES=$(cat $E/files.txt)
mkdir -p $O
export XDISP=:196 TPORT=18196 BUILD=$B
tests() {
  (cd tests/fff_print && $B/tests/fff_print/fff_print_tests "[SequentialPrint]" --durations yes) > $O/$1-fff.txt 2>&1; echo "fff rc=$?" >> $O/$1-fff.txt
  (cd src/slic3r-shared && $B/src/slic3r-shared/slic3r-shared-tests "[SequentialClearance]") > $O/$1-shared.txt 2>&1; echo "shared rc=$?" >> $O/$1-shared.txt
}
grep -q nozzle_boxes src/libslic3r/src/libslic3r/SequentialClearance.cpp || { echo "not head"; exit 1; }
tests head
for v in plain corner; do $E/tools/run.sh shots.py $O/after-$v $v; done
ctest --test-dir $B -j4 --output-on-failure > $O/ctest.txt 2>&1; echo "ctest rc=$?" >> $O/ctest.txt
echo "==> HEAD DONE"
mkdir -p $E/headsrc
for f in $FILES; do mkdir -p $E/headsrc/$(dirname $f); cp -p $f $E/headsrc/$f; cp $E/basesrc/$f $f; touch $f; done
grep -q nozzle_boxes src/libslic3r/src/libslic3r/SequentialClearance.cpp && { echo "base swap failed"; exit 1; }
cmake --build $B -j8 > $E/build-base.log 2>&1; echo "base build rc=$?"
tests base
for v in plain corner; do $E/tools/run.sh shots.py $O/before-$v $v; done
for f in $FILES; do cp $E/headsrc/$f $f; touch $f; done
grep -q nozzle_boxes src/libslic3r/src/libslic3r/SequentialClearance.cpp || { echo "head restore failed"; exit 1; }
cmake --build $B -j8 > $E/build-head.log 2>&1; echo "head build rc=$?"
echo "==> REDGREEN DONE"

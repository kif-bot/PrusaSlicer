#!/bin/bash
# Run from the workdir root inside the build env. Base sources with the head tests, then head.
set -u
E=evidence-772; B=build; FILES=$(cat $E/files.txt)
mkdir -p $E/headsrc
for f in $FILES; do mkdir -p $E/headsrc/$(dirname $f); cp -p $f $E/headsrc/$f; cp $E/basesrc/$f $f; touch $f; done
grep -q sequential_generic_gantry_height src/libslic3r/src/libslic3r/SequentialClearance.cpp && { echo "base swap failed"; exit 1; }
cmake --build $B -j8 > $E/build-base.log 2>&1; echo "base build rc=$?"
(cd tests/fff_print && $B/tests/fff_print/fff_print_tests "[SequentialPrint]") > $E/base-fff.txt 2>&1; echo "fff rc=$?" >> $E/base-fff.txt
(cd src/slic3r-shared && $B/src/slic3r-shared/slic3r-shared-tests "[SequentialClearance]") > $E/base-shared.txt 2>&1; echo "shared rc=$?" >> $E/base-shared.txt
export BUILD=$B
for v in tall short; do $E/tools/run.sh shots.py $E/before-$v $v; done
for f in $FILES; do cp $E/headsrc/$f $f; touch $f; done
grep -q sequential_generic_gantry_height src/libslic3r/src/libslic3r/SequentialClearance.cpp || { echo "head restore failed"; exit 1; }
cmake --build $B -j8 > $E/build-head.log 2>&1; echo "head build rc=$?"
(cd tests/fff_print && $B/tests/fff_print/fff_print_tests "[SequentialPrint]") > $E/head-fff.txt 2>&1; echo "fff rc=$?" >> $E/head-fff.txt
(cd src/slic3r-shared && $B/src/slic3r-shared/slic3r-shared-tests "[SequentialClearance]") > $E/head-shared.txt 2>&1; echo "shared rc=$?" >> $E/head-shared.txt
for v in tall short inband; do $E/tools/run.sh shots.py $E/after-$v $v; done
ctest --test-dir $B -j4 --output-on-failure > $E/ctest.txt 2>&1; echo "ctest rc=$?" >> $E/ctest.txt
echo "==> REDGREEN DONE"

#!/bin/bash
# Corner shots again: base sources (launcher only), then head (launcher, then everything).
set -u
E=evidence-906; B=build; O=$E/out; FILES=$(cat $E/files.txt)
export XDISP=:196 TPORT=18196 BUILD=$B
for f in $FILES; do cp $E/basesrc/$f $f; touch $f; done
grep -q nozzle_boxes src/libslic3r/src/libslic3r/SequentialClearance.cpp && { echo "base swap failed"; exit 1; }
cmake --build $B -j8 --target slic3r-app-launcher > $E/build-base2.log 2>&1; echo "base launcher rc=$?"
rm -rf $O/before-corner; $E/tools/run.sh shots.py $O/before-corner corner
for f in $FILES; do cp $E/headsrc/$f $f; touch $f; done
grep -q nozzle_boxes src/libslic3r/src/libslic3r/SequentialClearance.cpp || { echo "head restore failed"; exit 1; }
cmake --build $B -j8 --target slic3r-app-launcher > $E/build-head2.log 2>&1; echo "head launcher rc=$?"
rm -rf $O/after-corner; $E/tools/run.sh shots.py $O/after-corner corner
cmake --build $B -j8 > $E/build-head3.log 2>&1; echo "head build rc=$?"
echo "==> CORNER DONE"

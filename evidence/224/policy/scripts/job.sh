#!/bin/sh
# Usage: sh evidence-224p/run.sh   (in the workdir root)
B=build
E=evidence-224p
O=$E/out
SRC="src/libslic3r/src/libslic3r/Print.cpp src/slic3r-shared/src/Slic3r/App/DisplayStrings.cpp src/slic3r-app-cli/src/Slic3r/App/CLI/ProcessActions.cpp"
rm -rf $O; mkdir -p $O
FFF=$(find $B/tests -name 'fff_print_tests' -type f | head -1)
tests() { # $1 = base|head
  FFF=$(find $B/tests -name 'fff_print_tests' -type f | head -1)
  $FFF "Validation warns about an unusual layer height or extrusion width" > $O/$1-validation.txt 2>&1; echo "$1 validation exit $?"
  $FFF "A layer height up to 1.5 times the nozzle diameter slices" > $O/$1-slices.txt 2>&1; echo "$1 slices exit $?"
  $FFF "Validation skips the widths of features not printed" > $O/$1-901.txt 2>&1; echo "$1 #901 exit $?"
}
# Base: the sources of #901 (10f4035ea3) for the changed files, the head tests and SlicingStatus.hpp.
for f in $SRC; do cp $E/base-src/$f $f; done
touch $SRC  # the union of changed files was touched by the first run of this job
cmake --build $B -j8 > $O/base-build.log 2>&1; echo "base build exit $?"
grep -c 'LayerHeightAboveNozzleDiameter' src/libslic3r/src/libslic3r/Print.cpp
tests base
bash $E/run-cli.sh $B $O/cli-base
# Head.
for f in $SRC; do cp $E/head-src/$f $f; done
touch $SRC
cmake --build $B -j8 > $O/head-build.log 2>&1; echo "head build exit $?"
grep -c 'LayerHeightAboveNozzleDiameter' src/libslic3r/src/libslic3r/Print.cpp
tests head
bash $E/run-cli.sh $B $O/cli-head
ctest --test-dir $B -j4 --output-on-failure > $O/head-ctest.log 2>&1; echo "ctest exit $?"
tail -30 $O/head-ctest.log

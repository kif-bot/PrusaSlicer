#!/bin/sh
# Usage: sh evidence-224p-r2/run.sh   (in the workdir root)
B=build
E=evidence-224p-r2
O=$E/out
SRC="src/libslic3r/src/libslic3r/ConfigValidation.cpp src/libslic3r/include/libslic3r/SlicingStatus.hpp src/slic3r-shared/src/Slic3r/App/DisplayStrings.cpp src/libslic3r/src/libslic3r/Print.cpp"
rm -rf $O; mkdir -p $O
tests() { # $1 = base|head
  FFF=$(find $B/tests -name 'fff_print_tests' -type f | head -1)
  $FFF "Automatic widths below a layer height of 1.1 times the nozzle diameter are refused" > $O/$1-auto-1.1.txt 2>&1; echo "$1 auto-1.1 exit $?"
  $FFF "Validation warns about an unusual layer height or extrusion width" -c "first layer extrusion width of 11 times the nozzle diameter" > $O/$1-first-layer-11.txt 2>&1; echo "$1 first-layer-11 exit $?"
  $FFF "[ConfigValidation]" > $O/$1-config-validation.txt 2>&1; echo "$1 config-validation exit $?"
}
# Base: Print.cpp of a5d9ec9d2d (before the check of the resolved widths), ConfigValidation.cpp,
# SlicingStatus.hpp and DisplayStrings.cpp of c94de12ab9 (first layer width error); the head tests.
for f in $SRC; do cp $E/base-src/$f $f; done
for f in $(cat $E/touch.txt); do [ -e "$f" ] && touch "$f"; done
cmake --build $B -j8 > $O/base-build.log 2>&1; echo "base build exit $?"
grep -c 'ExcesiveExtrusionWidth' src/libslic3r/src/libslic3r/ConfigValidation.cpp
tests base
bash $E/run-cli.sh $B $O/cli-base
# Head.
for f in $SRC; do cp $E/head-src/$f $f; done
touch $SRC
cmake --build $B -j8 > $O/head-build.log 2>&1; echo "head build exit $?"
grep -c 'ExcesiveExtrusionWidth' src/libslic3r/src/libslic3r/ConfigValidation.cpp
tests head
FFF=$(find $B/tests -name 'fff_print_tests' -type f | head -1)
$FFF "[Print]" > $O/head-print-tag.txt 2>&1; echo "head [Print] exit $?"
bash $E/run-cli.sh $B $O/cli-head
ctest --test-dir $B -j4 --output-on-failure > $O/head-ctest.log 2>&1; echo "ctest exit $?"
tail -30 $O/head-ctest.log

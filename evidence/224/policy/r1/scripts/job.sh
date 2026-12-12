#!/bin/sh
# Usage: sh evidence-224p-r1/run.sh   (in the workdir root)
B=build
E=evidence-224p-r1
O=$E/out
SRC="src/libslic3r/src/libslic3r/Print.cpp src/slic3r-shared/src/Slic3r/App/DisplayStrings.cpp"
rm -rf $O; mkdir -p $O
tests() { # $1 = base|head
  FFF=$(find $B/tests -name 'fff_print_tests' -type f | head -1)
  for t in "Validation warns about an unusual layer height or extrusion width:validation" \
           "Validation allows a layer height of exactly 1.5 times the nozzle diameter:exact-1.5" \
           "A layer height up to 1.5 times the nozzle diameter slices:slices" \
           "Validation skips the widths of features not printed:901"; do
    name=${t%%:*}; out=${t##*:}
    $FFF "$name" > $O/$1-$out.txt 2>&1; echo "$1 $out exit $?"
  done
}
# Base: Print.cpp and DisplayStrings.cpp of 5995dc91a1 (review round 1 base), the head tests.
for f in $SRC; do cp $E/base-src/$f $f; done
for f in $(cat $E/touch.txt); do [ -e "$f" ] && touch "$f"; done
cmake --build $B -j8 > $O/base-build.log 2>&1; echo "base build exit $?"
grep -c 'raft ? layer_height : first_layer_height' src/libslic3r/src/libslic3r/Print.cpp
tests base
bash $E/run-cli.sh $B $O/cli-base
# Head.
for f in $SRC; do cp $E/head-src/$f $f; done
touch $SRC
cmake --build $B -j8 > $O/head-build.log 2>&1; echo "head build exit $?"
grep -c 'raft ? layer_height : first_layer_height' src/libslic3r/src/libslic3r/Print.cpp
tests head
bash $E/run-cli.sh $B $O/cli-head
ctest --test-dir $B -j4 --output-on-failure > $O/head-ctest.log 2>&1; echo "ctest exit $?"
tail -30 $O/head-ctest.log

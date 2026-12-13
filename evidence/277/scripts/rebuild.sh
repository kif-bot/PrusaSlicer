#!/bin/bash
# #277: rebuild the head after the diagnostic builds (the restored sources kept older times than their objects), run
# the new tests and the full ctest, then the head reproduction runs and the corpus, master vs head.
set -u
cd "$(dirname "$0")/.."
B=build; D=$B/src/slic3r-app-launcher; LB=src/libslic3r/src/libslic3r; O=e277/build2; rm -rf $O; mkdir -p $O
touch $LB/Print.cpp $LB/GCode/ConflictChecker.cpp $LB/GCode/WipeTower.cpp
cmake --build $B -j8 > $O/build-all.log 2>&1; echo "build all rc=$?" > $O/status.txt
echo "objects with the diagnostic strings: $(grep -rlc 'E277' $B/src/libslic3r --include='*.o' | wc -l)" >> $O/status.txt
echo "launcher with the diagnostic strings: $(grep -c 'E277 ' $D/slic3r-app-launcher)" >> $O/status.txt
cp $D/slic3r-app-launcher e277/launcher.head
T=$(find $B/tests -name fff_print_tests -type f -perm -u+x | head -1)
$T "[WipeTower]" > $O/tests-head.txt 2>&1; echo "tests head rc=$?" >> $O/status.txt
(cd $B && ctest -j4 --output-on-failure) > $O/ctest.txt 2>&1; echo "ctest rc=$?" >> $O/status.txt
bash e277/repro2.sh
echo all done >> $O/status.txt

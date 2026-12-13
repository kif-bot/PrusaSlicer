#!/bin/bash
# #277: build the head, run the new tests on the head and with the WipeTower.cpp of master, then the full ctest.
set -u
cd "$(dirname "$0")/.."
B=build; LB=src/libslic3r/src/libslic3r/GCode; O=e277/build; rm -rf $O; mkdir -p $O
TF="[WipeTower]"
cmake --build $B -j8 --target slic3r-app-launcher fff_print_tests > $O/build-head.log 2>&1; echo "build head rc=$?" > $O/status.txt
T=$(find $B/tests -name fff_print_tests -type f -perm -u+x | head -1); echo "tests=$T" >> $O/status.txt
cp $B/src/slic3r-app-launcher/slic3r-app-launcher e277/launcher.head
$T "$TF" > $O/tests-head.txt 2>&1; echo "tests head rc=$?" >> $O/status.txt
cp $LB/WipeTower.cpp e277/WipeTower.head.cpp; cp e277/WipeTower.master.cpp $LB/WipeTower.cpp; touch $LB/WipeTower.cpp
cmake --build $B -j8 --target fff_print_tests > $O/build-master.log 2>&1; echo "build master-wipetower rc=$?" >> $O/status.txt
for r in 1 2 3; do $T "$TF" > $O/tests-master-$r.txt 2>&1; echo "tests master run $r rc=$?" >> $O/status.txt; done
cp e277/WipeTower.head.cpp $LB/WipeTower.cpp; touch $LB/WipeTower.cpp
cmake --build $B -j8 > $O/build-all.log 2>&1; echo "build all rc=$?" >> $O/status.txt
(cd $B && ctest -j4 --output-on-failure) > $O/ctest.txt 2>&1; echo "ctest rc=$?" >> $O/status.txt
echo all done >> $O/status.txt

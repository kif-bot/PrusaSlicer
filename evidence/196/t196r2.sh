#!/bin/bash
# #196 round 2: tests on head, r1 (print.extruders()) and base GCode.cpp; full ctest; corpus on head.
G=src/libslic3r/src/libslic3r/GCode.cpp
touch $G tests/fff_print/test_multi.cpp tests/fff_print/test_line_context.cpp
T1="The filament end G-code is emitted for the used extruders only"
T2="The filament end G-code ends a tool started by a tool change of the custom G-codes"
T3="The filament end G-code ends the extruder of the wipe tower only"
EXE=build-prusaslicer3-u26/tests/fff_print/fff_print_tests
b() { cmake --build build-prusaslicer3-u26 --target fff_print_tests -j8 > b-$1.log 2>&1 || { echo "BUILD_FAIL $1"; grep -E " error" b-$1.log | head; exit 1; }; }
t() { E=$(find build-prusaslicer3-u26 -name fff_print_tests -type f -perm -u+x | head -1); $E "$T1" > t196r2-$1-multi.log 2>&1; echo EXIT=$? >> t196r2-$1-multi.log; $E "$T2" > t196r2-$1-tc.log 2>&1; echo EXIT=$? >> t196r2-$1-tc.log; $E "$T3" > t196r2-$1-wt.log 2>&1; echo EXIT=$? >> t196r2-$1-wt.log; }
b head; t head
cp GCode.cpp.r1 $G; b r1; t r1
cp GCode.cpp.base $G; b base; t base
cp GCode.cpp.head $G; touch $G
cmake --build build-prusaslicer3-u26 -j8 > b-full.log 2>&1; echo BUILD_EXIT=$? >> b-full.log; tail -1 b-full.log
rm -f src/slic3r-shared/test/data/physical_printer/*.json
(cd build-prusaslicer3-u26 && LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ctest -j4 > ../ctest196r2.log 2>&1; echo CTEST_EXIT=$? >> ../ctest196r2.log)
W=$PWD; B3=$W/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher; mkdir -p c196/head2/home
HOME=$W/c196/head2/home timeout 900 $B3 c196in/i196-ascii.3mf -g --output c196/head2/i196.gcode > c196/head2/i196.log 2>&1
diff c196/head/i196.gcode c196/head2/i196.gcode > c196/i196-r1-r2.diff; echo "r1 vs r2 diff lines: $(wc -l < c196/i196-r1-r2.diff)"
for f in t196r2-*.log; do echo "== $f"; grep -E "test cases|EXIT|FAILED" $f | head -4; done
tail -4 ctest196r2.log

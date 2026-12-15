#!/bin/bash
# Diagnostic of the regions at the sides of a painted box (temporary test, not committed). The build tree is at master
# 40fb171eca with the tests of the head; physical painting is the same there.
set -u
cd "$(dirname "$0")/../.."
B=build
T=$B/tests/fff_print/fff_print_tests
cp tests/fff_print/test_multi.cpp e276/r2/test_multi.cpp.keep
cat e276/r2/diag.cpp >> tests/fff_print/test_multi.cpp
cmake --build $B -j8 --target fff_print_tests > e276/r2/diag-build.log 2>&1; echo "build rc=$?"
$T "DIAG side regions" > e276/r2/diag.txt 2>&1; echo "diag rc=$?"
cp e276/r2/test_multi.cpp.keep tests/fff_print/test_multi.cpp
echo "all done"

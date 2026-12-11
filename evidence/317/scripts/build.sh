#!/bin/bash
# usage: e317/build.sh <tag: base|head>; puts the tag's SeamPlacer.cpp in place, builds everything, runs the new test
set -o pipefail
T=$1
F=src/libslic3r/src/libslic3r/GCode/SeamPlacer.cpp
cmp -s e317/$T-SeamPlacer.cpp $F || { cp e317/$T-SeamPlacer.cpp $F; touch $F; }
grep -c "max_depth" $F
mkdir -p e317/tests
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<deps prefix> -DCMAKE_JOB_POOLS=link=2 -DCMAKE_JOB_POOL_LINK=link > e317/configure-$T.log 2>&1 || { echo configure failed; tail -30 e317/configure-$T.log; exit 1; }
cmake --build build -j6 > e317/build-$T.log 2>&1 || { echo build failed; grep -E "error|FAILED" e317/build-$T.log | head -40; exit 1; }
echo "build ok"
./build/tests/fff_print/fff_print_tests "Seam of an inner loop far from the outer seam" -s > e317/tests/test-$T.txt 2>&1; echo "test exit=$?"
grep -E "inner loop seams|SECTION|with expansion|passed|failed|FAILED|PASSED" e317/tests/test-$T.txt | head -30
./build/tests/fff_print/fff_print_tests "[Seams]" > e317/tests/seams-$T.txt 2>&1; echo "seams exit=$?"; tail -n 4 e317/tests/seams-$T.txt
echo "==> build.sh done."

#!/bin/bash
# usage: e315/build.sh <tag: base|head>; builds everything, runs the new tests and the seam tests
set -o pipefail
T=$1
mkdir -p e315/tests
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<deps prefix> -DCMAKE_JOB_POOLS=link=2 -DCMAKE_JOB_POOL_LINK=link > e315/configure-$T.log 2>&1 || { echo configure failed; tail -30 e315/configure-$T.log; exit 1; }
cmake --build build -j6 > e315/build-$T.log 2>&1 || { echo build failed; grep -E "error|FAILED" e315/build-$T.log | head -40; exit 1; }
echo "build ok"
./build/tests/fff_print/fff_print_tests "Seam keeps away from the anchors of a bridge" -s > e315/tests/test-$T.txt 2>&1; echo "bridge test exit=$?"
grep -E "seam_position|lie within|passed|failed|FAILED|PASSED" e315/tests/test-$T.txt | head -30
./build/tests/fff_print/fff_print_tests "Common points next to an overhang rank as overhangs" > e315/tests/unit-$T.txt 2>&1; echo "unit test exit=$?"; tail -n 3 e315/tests/unit-$T.txt
./build/tests/fff_print/fff_print_tests "[Seams]" > e315/tests/seams-$T.txt 2>&1; echo "seams exit=$?"; tail -n 4 e315/tests/seams-$T.txt
echo "==> build.sh done."

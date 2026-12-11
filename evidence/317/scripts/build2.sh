#!/bin/bash
# usage: e317/build2.sh <tag: base|mut|head>; puts the tag's SeamPlacer.cpp in place, builds, runs the two new tests
set -o pipefail
T=$1
F=src/libslic3r/src/libslic3r/GCode/SeamPlacer.cpp
cmp -s e317/$T-SeamPlacer.cpp $F || { cp e317/$T-SeamPlacer.cpp $F; touch $F; }
grep -c "max_depth" $F; grep "const double max_depth" $F
mkdir -p e317/tests/r3
cmake --build build -j6 > e317/build2-$T.log 2>&1 || { echo build failed; grep -E "error|FAILED" e317/build2-$T.log | head -40; exit 1; }
echo "build ok"
for t in "Seam of an inner loop far from the outer seam" "Seam of an inner loop of the same wall"; do
  ./build/tests/fff_print/fff_print_tests "$t" > "e317/tests/r3/$T-${t// /_}.txt" 2>&1; echo "$T: $t: exit=$?"
  tail -n 3 "e317/tests/r3/$T-${t// /_}.txt"
done
./build/tests/fff_print/fff_print_tests "[Seams]" > e317/tests/r3/seams-$T.txt 2>&1; echo "seams exit=$?"; tail -n 3 e317/tests/r3/seams-$T.txt
echo "==> build2.sh done."

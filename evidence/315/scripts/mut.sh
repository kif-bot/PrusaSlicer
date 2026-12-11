#!/bin/bash
# usage: e315/mut.sh; runs the unit test with the cap of the extension mutated, then restores it
F=src/libslic3r/src/libslic3r/GCode/SeamPerimeters.cpp
cp $F e315/SeamPerimeters.cpp.orig
for k in 0.5 2.0 3.0; do
  sed "s/double remaining{max_extension};/double remaining{$k * max_extension};/" e315/SeamPerimeters.cpp.orig > $F
  grep -c "remaining{$k \* max_extension}" $F
  cmake --build build -j6 --target fff_print_tests > e315/mut-build-$k.log 2>&1 || { echo "mutant $k build failed"; tail -20 e315/mut-build-$k.log; }
  ./build/tests/fff_print/fff_print_tests "Common points next to an overhang rank as overhangs" > e315/tests/mut-$k.txt 2>&1; echo "cap x$k: unit test exit=$?"
  grep -E "FAILED|test cases" e315/tests/mut-$k.txt | head -6
done
cp e315/SeamPerimeters.cpp.orig $F
echo "==> mut.sh done."

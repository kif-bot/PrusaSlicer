#!/bin/bash
# Three builds in turn: master + new tests (without the LayerInfo unit tests), r1 + new tests, head.
set -o pipefail
mkdir -p evidence-316/tests
build() {
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<deps prefix> -DCMAKE_JOB_POOLS=link=2 -DCMAKE_JOB_POOL_LINK=link > evidence-316/configure-$1.log 2>&1 || { echo "configure $1 failed"; tail -30 evidence-316/configure-$1.log; exit 1; }
  cmake --build build -j6 > evidence-316/build-$1.log 2>&1 || { echo "build $1 failed"; grep -E "error|FAILED" evidence-316/build-$1.log | head -40; exit 1; }
  echo "build $1 ok"
}
bash evidence-316/r2/swap.sh master; build r2master
./build/tests/fff_print/fff_print_tests "Painted seam holds with XY size compensation" > evidence-316/tests/r2-master.txt 2>&1; echo "master test exit=$?"; tail -n 4 evidence-316/tests/r2-master.txt
bash evidence-316/r2/swap.sh r1; build r2r1
./build/tests/fff_print/fff_print_tests "Perimeter undoes the XY size compensation" "Perimeter keeps a loop that the XY size compensation fused" "Painted seam holds with XY size compensation" > evidence-316/tests/r2-r1.txt 2>&1; echo "r1 test exit=$?"; tail -n 4 evidence-316/tests/r2-r1.txt
bash evidence-316/r2/swap.sh head; build r2head
./build/tests/fff_print/fff_print_tests "Perimeter undoes the XY size compensation" "Perimeter keeps a loop that the XY size compensation fused" "Painted seam holds with XY size compensation" > evidence-316/tests/r2-head.txt 2>&1; echo "head test exit=$?"; tail -n 4 evidence-316/tests/r2-head.txt
./build/tests/fff_print/fff_print_tests "[Seams]" > evidence-316/tests/r2-head-seams.txt 2>&1; echo "seams tests exit=$?"; tail -n 3 evidence-316/tests/r2-head-seams.txt
bash evidence-316/ctest.sh r2head
bash evidence-316/corpus/slice.sh r2head
echo "==> run.sh done."

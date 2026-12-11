#!/bin/bash
# The new tests on r1 (to show the split case failing) and on head.
set -o pipefail
N="Perimeter undoes the XY size compensation,Perimeter keeps a loop that the XY size compensation fused,Painted seam holds with XY size compensation"
for v in r1 head; do
  bash evidence-316/r2/swap.sh $v
  cmake --build build -j6 > evidence-316/build-r2$v-b.log 2>&1 || { echo "build $v failed"; grep -E "error|FAILED" evidence-316/build-r2$v-b.log | head; exit 1; }
  ./build/tests/fff_print/fff_print_tests "$N" > evidence-316/tests/r2-$v.txt 2>&1; echo "$v test exit=$?"; tail -n 3 evidence-316/tests/r2-$v.txt
done
echo "==> r1check.sh done."

#!/usr/bin/env bash
# Review round 2: the variant without step 1 of a change (the held printer is not written before the
# kept copy is deleted), then the head: focused tests and the full ctest. Build dir: build.
set -u
TESTS=(
  "[PhysicalPrinterStorage]"
  "A physical printer which cannot be stored is reported and stays as stored"
  "A migrated physical printer whose file cannot be written is used as migrated"
  "A stored physical printer file which cannot be loaded is kept and reported"
)
apply() { ( cd "evidence-639/r1/$1" && find . -type f ) | while read -r f; do cp "evidence-639/r1/$1/$f" "$f"; touch "$f"; done; }
t=build/src/slic3r-shared/slic3r-shared-tests
mkdir -p evidence-639/r2
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<deps prefix> > evidence-639/r2/configure.log 2>&1 || { echo CONFIGURE FAILED; tail -30 evidence-639/r2/configure.log; exit 1; }
v=no-step1; out=evidence-639/r2/out-$v; mkdir -p "$out"
apply "variants/$v"
cmake --build build -j8 > "$out/build.log" 2>&1 && echo "BUILD OK $v" || { echo "BUILD FAILED $v"; grep -n error "$out/build.log" | head; }
( cd "$(dirname "$t")" && ./slic3r-shared-tests "[PhysicalPrinterStorage]" ) > "$out/storage-tests.txt" 2>&1; echo "$v storage rc=$?"; tail -3 "$out/storage-tests.txt"
apply current
out=evidence-639/r2/out-head; mkdir -p "$out"
cmake --build build -j8 > "$out/build.log" 2>&1 && echo "BUILD OK head" || { echo "BUILD FAILED head"; grep -n error "$out/build.log" | head; echo '==> Done.'; exit 1; }
i=0
for name in "${TESTS[@]}"; do
  i=$((i+1))
  ( cd "$(dirname "$t")" && ./slic3r-shared-tests "$name" ) > "$out/focused-$i.txt" 2>&1
  echo "[$name] rc=$?"; tail -3 "$out/focused-$i.txt"
done
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir build -j4 --output-on-failure > "$out/ctest.log" 2>&1; echo "ctest rc=$?"
tail -5 "$out/ctest.log"
echo '==> Done.'

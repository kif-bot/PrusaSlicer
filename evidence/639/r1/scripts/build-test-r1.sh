#!/usr/bin/env bash
# Review round 1: the variants (the new tests run on code without the fix), then the head with the
# full ctest. Build dir: build. One build at a time.
set -u
TESTS=(
  "[PhysicalPrinterStorage]"
  "A physical printer which cannot be stored is reported and stays as stored"
  "A migrated physical printer whose file cannot be written is used as migrated"
  "A stored physical printer file which cannot be loaded is kept and reported"
)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<deps prefix> > evidence-639/r1-configure.log 2>&1 || { echo CONFIGURE FAILED; tail -50 evidence-639/r1-configure.log; exit 1; }
run_focused() {
  local out=$1
  local t=build/src/slic3r-shared/slic3r-shared-tests
  local i=0
  for name in "${TESTS[@]}"; do
    i=$((i+1))
    ( cd "$(dirname "$t")" && ./slic3r-shared-tests "$name" ) > "$out/focused-$i.txt" 2>&1
    echo "[$name] rc=$?"; tail -3 "$out/focused-$i.txt"
  done
}
build_and_test() {
  local label=$1 out=evidence-639/r1/out-$1
  mkdir -p "$out"
  cmake --build build -j8 > "$out/build.log" 2>&1 || { echo "BUILD FAILED $label"; grep -n "error" "$out/build.log" | head -60; return 1; }
  echo "BUILD OK $label"
  run_focused "$out"
}
for v in pre-r1 no-keepgiven; do
  ( cd evidence-639/r1/variants/$v && find . -type f ) | while read -r f; do cp "evidence-639/r1/variants/$v/$f" "$f"; touch "$f"; done
  build_and_test "$v"
done
( cd evidence-639/r1/current && find . -type f ) | while read -r f; do cp "evidence-639/r1/current/$f" "$f"; touch "$f"; done
build_and_test head || { echo '==> Done.'; exit 1; }
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir build -j4 --output-on-failure > evidence-639/r1/out-head/ctest.log 2>&1; echo "ctest rc=$?"
tail -40 evidence-639/r1/out-head/ctest.log
echo '==> Done.'

#!/bin/bash
# E17 S4: master vs S4 vs S4 + held-end reversal, one build tree, sources swapped per variant.
# Run from the source root (synced from the S4 branch, master Fill.cpp) with DEPS_PREFIX, BUILD_DIR.
# Staged in e17job/s4/: ExtrusionOrder.master.cpp, Fill.rev.cpp (the held-end reversal), cases.txt.
# Results: e17job/s4/{logs,out-*}. NO_REV=1 skips the s4rev variant.
set -u
ROOT=$PWD; J=$ROOT/e17job; T=$J/s4; LOG=$T/logs; B=${BUILD_DIR:-$ROOT/build}
ORDER=src/libslic3r/src/libslic3r/GCode/ExtrusionOrder.cpp
FILL=src/libslic3r/src/libslic3r/Fill/Fill.cpp
TESTS=$B/tests/fff_print/fff_print_tests
mkdir -p "$LOG"; : > "$LOG/summary.txt"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
for m in seam_test_object.3mf frog_legs.obj extruder_idler.obj bridge.obj 20mm_cube.obj; do cp tests/data/$m "$J/models/"; done
ls "$J/models" > "$LOG/models.txt"
cp "$ORDER" "$T/ExtrusionOrder.s4.cpp"; cp "$FILL" "$T/Fill.master.cpp"
restore() { cp "$T/ExtrusionOrder.s4.cpp" "$ORDER"; cp "$T/Fill.master.cpp" "$FILL"; }
trap restore EXIT
[ -f "$B/CMakeCache.txt" ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" > "$LOG/configure.log" 2>&1 || { S "configure FAILED"; exit 1; }
slices() { # slices TAG
  rm -rf "$J/out"; mkdir -p "$J/out" "$J/logs"; : > "$J/logs/summary.txt"
  BUILD_DIR=$B SKIP_BUILD=1 CASES=s4/cases.txt bash "$J/run.sh" > "$LOG/run-$1.log" 2>&1
  rm -rf "$T/out-$1"; mv "$J/out" "$T/out-$1"; cp "$J/logs/summary.txt" "$LOG/slices-$1.txt"
  S "slices $1: $(grep -c ' g$' "$LOG/slices-$1.txt") ok, $(grep -c FAILED "$LOG/slices-$1.txt") failed"; }
variant() { # variant TAG ORDER_SRC FILL_SRC [all]
  cp "$2" "$ORDER"; cp "$3" "$FILL"
  if [ "${4:-}" = all ]; then cmake --build "$B" -j8 > "$LOG/build-$1.log" 2>&1
  else cmake --build "$B" -j8 --target slic3r-app-launcher fff_print_tests > "$LOG/build-$1.log" 2>&1; fi \
    || { S "$1 build FAILED"; tail -60 "$LOG/build-$1.log"; exit 1; }
  S "$1 build ok"
  for tag in "[BridgeFirstE17]"; do
    "$TESTS" "$tag" > "$LOG/test-$1-${tag//[\[\]]/}.txt" 2>&1
    S "$1 $tag: rc=$? $(tail -3 "$LOG/test-$1-${tag//[\[\]]/}.txt" | tr '\n' ' ')"; done
  slices "$1"; }
variant master "$T/ExtrusionOrder.master.cpp" "$T/Fill.master.cpp"
if [ "${NO_REV:-0}" = 1 ]; then
  variant s4 "$T/ExtrusionOrder.s4.cpp" "$T/Fill.master.cpp" all; FINAL=s4
else
  variant s4rev "$T/ExtrusionOrder.s4.cpp" "$T/Fill.rev.cpp"
  variant s4 "$T/ExtrusionOrder.s4.cpp" "$T/Fill.master.cpp" all; FINAL=s4
fi
for tag in "[Bridging]" "[Fill]" "[Perimeters]" "[Shells]" "[GCode]" "[ArachneStubs177]" "[ArachneInnerCorner176]"; do
  "$TESTS" "$tag" > "$LOG/tag-${tag//[\[\]]/}.txt" 2>&1; S "$FINAL tag $tag: rc=$? $(tail -2 "$LOG/tag-${tag//[\[\]]/}.txt" | tr '\n' ' ')"; done
(cd "$B" && ctest -j4 --output-on-failure --timeout 1800 > "$LOG/ctest.txt" 2>&1); S "$FINAL ctest rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest.txt")"
grep -A30 'The following tests FAILED' "$LOG/ctest.txt" >> "$LOG/summary.txt"
S "==> Done."

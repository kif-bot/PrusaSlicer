#!/bin/bash
# E17 S4 round 2: master vs r1 (4ad8521895) vs r2 (branch head), one build tree, sources swapped per variant.
# Run from the source root (synced from the r2 head) with DEPS_PREFIX, BUILD_DIR.
# Staged in e17job/s4r2/: ExtrusionOrder.{master,r1}.cpp, Fill.{master,r1}.cpp, cases.txt, base.txt.
# r1 sources run with the r2 tests: [BridgeFirstE17] is expected to fail only the flange (ring) check.
# Results: e17job/s4r2/{logs,out-*}.
set -u
ROOT=$PWD; J=$ROOT/e17job; T=$J/s4r2; LOG=$T/logs; B=${BUILD_DIR:-$ROOT/build}
ORDER=src/libslic3r/src/libslic3r/GCode/ExtrusionOrder.cpp
FILL=src/libslic3r/src/libslic3r/Fill/Fill.cpp
TESTS=$B/tests/fff_print/fff_print_tests
mkdir -p "$LOG" "$J/models"; : > "$LOG/summary.txt"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
S "base: $(cat "$T/base.txt")"
for m in seam_test_object.3mf frog_legs.obj extruder_idler.obj bridge.obj 20mm_cube.obj; do cp tests/data/$m "$J/models/"; done
ls "$J/models" > "$LOG/models.txt"
cp "$ORDER" "$T/ExtrusionOrder.r2.cpp"; cp "$FILL" "$T/Fill.r2.cpp"
restore() { cp "$T/ExtrusionOrder.r2.cpp" "$ORDER"; cp "$T/Fill.r2.cpp" "$FILL"; }
trap restore EXIT
[ -f "$B/CMakeCache.txt" ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" > "$LOG/configure.log" 2>&1 || { S "configure FAILED"; exit 1; }
slices() { # slices TAG
  rm -rf "$J/out"; mkdir -p "$J/out" "$J/logs"; : > "$J/logs/summary.txt"
  BUILD_DIR=$B SKIP_BUILD=1 CASES=s4r2/cases.txt bash "$J/run.sh" > "$LOG/run-$1.log" 2>&1
  rm -rf "$T/out-$1"; mv "$J/out" "$T/out-$1"; cp "$J/logs/summary.txt" "$LOG/slices-$1.txt"
  S "slices $1: $(grep -c ' g$' "$LOG/slices-$1.txt") ok, $(grep -c FAILED "$LOG/slices-$1.txt") failed"; }
tags() { # tags TAG [tag...]
  local v=$1; shift
  for tag in "$@"; do
    "$TESTS" "$tag" > "$LOG/test-$v-${tag//[\[\]]/}.txt" 2>&1
    S "$v $tag: rc=$? $(tail -3 "$LOG/test-$v-${tag//[\[\]]/}.txt" | tr '\n' ' ')"; done; }
variant() { # variant TAG ORDER_SRC FILL_SRC [all]
  cp "$2" "$ORDER"; cp "$3" "$FILL"
  if [ "${4:-}" = all ]; then cmake --build "$B" -j8 > "$LOG/build-$1.log" 2>&1
  else cmake --build "$B" -j8 --target slic3r-app-launcher fff_print_tests > "$LOG/build-$1.log" 2>&1; fi \
    || { S "$1 build FAILED"; tail -60 "$LOG/build-$1.log"; exit 1; }
  S "$1 build ok"; }
variant master "$T/ExtrusionOrder.master.cpp" "$T/Fill.master.cpp"
tags master "[BridgeFirstE17]" "[BridgeStartE17]"
slices master
variant r1 "$T/ExtrusionOrder.r1.cpp" "$T/Fill.r1.cpp"
tags r1 "[BridgeFirstE17]" "[BridgeStartE17]"
slices r1
variant r2 "$T/ExtrusionOrder.r2.cpp" "$T/Fill.r2.cpp" all
tags r2 "[Bridging]" "[BridgeFirstE17]" "[BridgeStartE17]" "[Fill]" "[Perimeters]" "[Shells]" "[GCode]"
slices r2
(cd "$B" && ctest -j4 --output-on-failure --timeout 1800 > "$LOG/ctest.txt" 2>&1); S "r2 ctest rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest.txt")"
grep -A30 'The following tests FAILED' "$LOG/ctest.txt" >> "$LOG/summary.txt"
S "==> Done."

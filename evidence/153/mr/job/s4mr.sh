#!/bin/bash
# E17 S4 merge-result build: new master (with #962) vs the merge head, one build tree.
# Run from the source root (synced from the merge head) with DEPS_PREFIX, BUILD_DIR.
# Staged in e17job/s4mr/: ExtrusionOrder.master.cpp, Fill.master.cpp, cases.txt, base.txt.
set -u
ROOT=$PWD; J=$ROOT/e17job; T=$J/s4mr; LOG=$T/logs; B=${BUILD_DIR:-$ROOT/build}
ORDER=src/libslic3r/src/libslic3r/GCode/ExtrusionOrder.cpp
FILL=src/libslic3r/src/libslic3r/Fill/Fill.cpp
TESTS=$B/tests/fff_print/fff_print_tests; LTESTS=$B/tests/libslic3r/libslic3r_tests
# A fresh run (not SKIP_MASTER) keeps the previous logs aside.
[ "${SKIP_MASTER:-0}" != 1 ] && [ -d "$LOG" ] && mv "$LOG" "$LOG.prev-$(date +%s)"
mkdir -p "$LOG" "$J/models"; : >> "$LOG/summary.txt"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
S "master: $(cat "$T/base.txt")"
for m in extruder_idler.obj; do cp tests/data/$m "$J/models/"; done
cp "$ORDER" "$T/ExtrusionOrder.head.cpp"; cp "$FILL" "$T/Fill.head.cpp"
restore() { cp "$T/ExtrusionOrder.head.cpp" "$ORDER"; cp "$T/Fill.head.cpp" "$FILL"; }
trap restore EXIT
[ -f "$B/CMakeCache.txt" ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" > "$LOG/configure.log" 2>&1 || { S "configure FAILED"; exit 1; }
slices() { # slices TAG
  rm -rf "$J/out"; mkdir -p "$J/out" "$J/logs"; : > "$J/logs/summary.txt"
  BUILD_DIR=$B SKIP_BUILD=1 CASES=s4mr/cases.txt bash "$J/run.sh" > "$LOG/run-$1.log" 2>&1
  rm -rf "$T/out-$1"; mv "$J/out" "$T/out-$1"; cp "$J/logs/summary.txt" "$LOG/slices-$1.txt"
  S "slices $1: $(grep -c ' g$' "$LOG/slices-$1.txt") ok, $(grep -c FAILED "$LOG/slices-$1.txt") failed"; }
# SKIP_MASTER=1 resumes after an OOM once the master slices exist.
if [ "${SKIP_MASTER:-0}" != 1 ]; then
cp "$T/ExtrusionOrder.master.cpp" "$ORDER"; cp "$T/Fill.master.cpp" "$FILL"
cmake --build "$B" -j8 --target slic3r-app-launcher > "$LOG/build-master.log" 2>&1 || { S "master build FAILED"; tail -60 "$LOG/build-master.log"; exit 1; }
S "master build ok"; slices master
else S "master skipped (out-master kept)"; fi
restore
cmake --build "$B" -j8 > "$LOG/build-head.log" 2>&1 || { S "head build FAILED"; tail -60 "$LOG/build-head.log"; exit 1; }
S "head build ok"
for tag in "[Bridging]" "[BridgeFirstE17]" "[BridgeStartE17]" "[Fill]" "[Perimeters]" "[Shells]" "[GCode]"; do
  "$TESTS" "$tag" > "$LOG/tag-${tag//[\[\]]/}.txt" 2>&1; S "head $tag: rc=$? $(tail -2 "$LOG/tag-${tag//[\[\]]/}.txt" | tr '\n' ' ')"; done
"$LTESTS" "[ArachneOrderE17]" > "$LOG/tag-ArachneOrderE17.txt" 2>&1; S "head [ArachneOrderE17]: rc=$? $(tail -2 "$LOG/tag-ArachneOrderE17.txt" | tr '\n' ' ')"
slices head
(cd "$B" && ctest -j4 --output-on-failure --timeout 1800 > "$LOG/ctest.txt" 2>&1); rc=$?
S "head ctest rc=$rc $(grep -E 'tests passed|tests failed' "$LOG/ctest.txt")"
grep -A30 'The following tests FAILED' "$LOG/ctest.txt" >> "$LOG/summary.txt"
if [ $rc != 0 ]; then
  (cd "$B" && ctest -j4 --rerun-failed --output-on-failure --timeout 1800 > "$LOG/ctest-rerun.txt" 2>&1)
  S "head ctest rerun-failed rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest-rerun.txt")"; fi
S "==> Done."

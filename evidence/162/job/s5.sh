#!/bin/bash
# E17 S5 (#162): master vs S5 in one build tree, PerimeterGenerator.cpp swapped per variant.
# Run from the source root (synced from the S5 head) with DEPS_PREFIX and BUILD_DIR set.
# Staged in e17job/s5/: PerimeterGenerator.master.cpp, cases.txt, base.txt, head.txt; e17job/run.sh, e17job/models/.
# The test file is the S5 one in both variants, so [ClassicOrderE17] runs on master too.
# Results: e17job/s5/{logs,out-master,out-s5}.
set -u
ROOT=$PWD; J=$ROOT/e17job; T=$J/s5; LOG=$T/logs; B=${BUILD_DIR:-$ROOT/build}
PG=src/libslic3r/src/libslic3r/PerimeterGenerator.cpp
TESTS=$B/tests/fff_print/fff_print_tests
mkdir -p "$LOG" "$J/models"; : > "$LOG/summary.txt"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
S "master $(cat "$T/base.txt"), S5 $(cat "$T/head.txt")"
for m in seam_test_object.3mf frog_legs.obj extruder_idler.obj bridge.obj 20mm_cube.obj; do cp tests/data/$m "$J/models/"; done
cp "$PG" "$T/PerimeterGenerator.s5.cpp"
restore() { cp "$T/PerimeterGenerator.s5.cpp" "$PG"; touch "$PG"; }
trap restore EXIT
[ -f "$B/CMakeCache.txt" ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" > "$LOG/configure.log" 2>&1 || { S "configure FAILED"; tail -40 "$LOG/configure.log"; exit 1; }
slices() { # slices TAG
  rm -rf "$J/out"; mkdir -p "$J/out" "$J/logs"; : > "$J/logs/summary.txt"
  BUILD_DIR=$B SKIP_BUILD=1 CASES=s5/cases.txt bash "$J/run.sh" > "$LOG/run-$1.log" 2>&1
  rm -rf "$T/out-$1"; mv "$J/out" "$T/out-$1"; cp "$J/logs/summary.txt" "$LOG/slices-$1.txt"
  S "slices $1: $(grep -c ' g$' "$LOG/slices-$1.txt") ok, $(grep -c FAILED "$LOG/slices-$1.txt") failed"; }
tags() { # tags VARIANT TAG...
  local v=$1; shift
  for tag in "$@"; do local f="$LOG/test-$v-${tag//[\[\]]/}.txt"
    "$TESTS" "$tag" > "$f" 2>&1; S "$v $tag: rc=$? $(tail -3 "$f" | tr '\n' ' ')"; done; }
# master: the S5 tests against master's traverse_loops_classic()
cp "$T/PerimeterGenerator.master.cpp" "$PG"; touch "$PG"
grep -q 'Chain the siblings deepest first' "$PG" && { S "master swap FAILED"; exit 1; }
cmake --build "$B" -j8 --target slic3r-app-launcher fff_print_tests > "$LOG/build-master.log" 2>&1 || { S "master build FAILED"; tail -60 "$LOG/build-master.log"; exit 1; }
S "master build ok"
"$TESTS" "[ClassicOrderE17]" -r compact > "$LOG/test-master-ClassicOrderE17-compact.txt" 2>&1
tags master "[ClassicOrderE17]" "[Perimeters]"
slices master
# S5
restore
grep -q 'Chain the siblings deepest first' "$PG" || { S "S5 restore FAILED"; exit 1; }
cmake --build "$B" -j8 > "$LOG/build-s5.log" 2>&1 || { S "S5 build FAILED"; tail -60 "$LOG/build-s5.log"; exit 1; }
S "S5 build ok"
"$TESTS" "[ClassicOrderE17]" -r compact > "$LOG/test-s5-ClassicOrderE17-compact.txt" 2>&1
tags s5 "[ClassicOrderE17]" "[Perimeters]" "[Seams]" "[GCode]" "[Fill]" "[Bridging]" "[Shells]"
slices s5
(cd "$B" && ctest -j4 --output-on-failure --timeout 1800 > "$LOG/ctest.txt" 2>&1); rc=$?
S "s5 ctest rc=$rc $(grep -E 'tests passed|tests failed' "$LOG/ctest.txt")"
grep -A30 'The following tests FAILED' "$LOG/ctest.txt" >> "$LOG/summary.txt"
if [ $rc != 0 ]; then
  (cd "$B" && ctest -j4 --rerun-failed --output-on-failure --timeout 1800 > "$LOG/ctest-rerun.txt" 2>&1)
  S "s5 ctest rerun-failed rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest-rerun.txt")"; fi
# s5dbg: S5 with a stderr line per sibling set of mixed depths (the only case where S5 changes the order),
# launcher only, Classic cases only. Shows which layers S5 can change and that a hole loop is involved.
python3 -B "$T/s5dbg.py" "$PG" && touch "$PG"
cmake --build "$B" -j8 --target slic3r-app-launcher > "$LOG/build-s5dbg.log" 2>&1 && S "s5dbg build ok" || { S "s5dbg build FAILED"; tail -40 "$LOG/build-s5dbg.log"; }
if grep -q 's5dbg build ok' "$LOG/summary.txt"; then
  grep -E -- '--perimeter-generator classic' "$T/cases.txt" > "$T/cases-dbg.txt"
  rm -rf "$J/out"; mkdir -p "$J/out" "$J/logs"; : > "$J/logs/summary.txt"
  BUILD_DIR=$B SKIP_BUILD=1 CASES=s5/cases-dbg.txt bash "$J/run.sh" > "$LOG/run-s5dbg.log" 2>&1
  rm -rf "$T/out-s5dbg"; mv "$J/out" "$T/out-s5dbg"
  for d in "$T"/out-s5dbg/*/; do c=$(basename "$d")
    cat "$d"/log-*.txt | grep '^S5MIX' > "$LOG/s5dbg-$c.raw" || true
    S "s5dbg $c: mixed sibling sets $(wc -l < "$LOG/s5dbg-$c.raw") on $(awk '{print $3}' "$LOG/s5dbg-$c.raw" | sort -un | wc -l) layers, with a shallower hole loop $(awk '$8 > 0' "$LOG/s5dbg-$c.raw" | wc -l), without $(awk '$8 == 0' "$LOG/s5dbg-$c.raw" | wc -l)"
    sort "$LOG/s5dbg-$c.raw" | uniq -c | sort -k4,4n > "$LOG/s5dbg-$c.txt"; rm -f "$LOG/s5dbg-$c.raw"
    rm -f "$d/out.gcode" "$d/out.gcode.gz"; done
fi
restore
S "==> Done."

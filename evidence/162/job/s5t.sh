#!/bin/bash
# E17 S5 tests-only rerun (test file changed, PerimeterGenerator.cpp not): [ClassicOrderE17] on master and S5,
# tags and full ctest on S5. Same tree and staging as s5.sh. Results: e17job/s5/logs-t/.
set -u
ROOT=$PWD; J=$ROOT/e17job; T=$J/s5; LOG=$T/logs-t; B=${BUILD_DIR:-$ROOT/build}
PG=src/libslic3r/src/libslic3r/PerimeterGenerator.cpp
TESTS=$B/tests/fff_print/fff_print_tests
mkdir -p "$LOG"; : > "$LOG/summary.txt"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
S "master $(cat "$T/base.txt"), S5 $(cat "$T/head.txt")"
cp "$PG" "$T/PerimeterGenerator.s5.cpp"
restore() { cp "$T/PerimeterGenerator.s5.cpp" "$PG"; touch "$PG"; }
trap restore EXIT
tags() { local v=$1; shift
  for tag in "$@"; do local f="$LOG/test-$v-${tag//[\[\]]/}.txt"
    "$TESTS" "$tag" > "$f" 2>&1; S "$v $tag: rc=$? $(tail -3 "$f" | tr '\n' ' ')"; done; }
cp "$T/PerimeterGenerator.master.cpp" "$PG"; touch "$PG"
grep -q 'Chain the siblings deepest first' "$PG" && { S "master swap FAILED"; exit 1; }
cmake --build "$B" -j8 --target fff_print_tests > "$LOG/build-master.log" 2>&1 || { S "master build FAILED"; tail -60 "$LOG/build-master.log"; exit 1; }
S "master build ok"
"$TESTS" "[ClassicOrderE17]" -r compact > "$LOG/test-master-ClassicOrderE17-compact.txt" 2>&1
tags master "[ClassicOrderE17]" "[Perimeters]"
restore
cmake --build "$B" -j8 > "$LOG/build-s5.log" 2>&1 || { S "S5 build FAILED"; tail -60 "$LOG/build-s5.log"; exit 1; }
S "S5 build ok"
"$TESTS" "[ClassicOrderE17]" -r compact > "$LOG/test-s5-ClassicOrderE17-compact.txt" 2>&1
tags s5 "[ClassicOrderE17]" "[Perimeters]" "[Seams]" "[GCode]" "[Fill]" "[Bridging]" "[Shells]"
(cd "$B" && ctest -j4 --output-on-failure --timeout 1800 > "$LOG/ctest.txt" 2>&1); rc=$?
S "s5 ctest rc=$rc $(grep -E 'tests passed|tests failed' "$LOG/ctest.txt")"
grep -A30 'The following tests FAILED' "$LOG/ctest.txt" >> "$LOG/summary.txt"
if [ $rc != 0 ]; then
  (cd "$B" && ctest -j4 --rerun-failed --output-on-failure --timeout 1800 > "$LOG/ctest-rerun.txt" 2>&1)
  S "s5 ctest rerun-failed rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest-rerun.txt")"; fi
S "==> Done."

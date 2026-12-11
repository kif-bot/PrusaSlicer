#!/bin/bash
# #148 r1 round: incremental build of the fix head in the existing build tree, [Multi] on the fix and on
# master's PrintObject.cpp, then the fix restored and the full ctest. Run from the root of the source tree,
# with 8 CPUs. BUILD_DIR is the persistent build tree (a named cache). stage.sh puts the master
# PrintObject.cpp into t148/master-src/ and the files changed since the last build into t148/touch.txt
# (the sync keeps mtimes, so they are touched to make ninja rebuild them).
set -u
ROOT=$PWD; T=$ROOT/t148; LOG=$T/logs-r1; B=${BUILD_DIR:-$ROOT/build}
LIB=$ROOT/src/libslic3r/src/libslic3r
TEST=$B/tests/fff_print/fff_print_tests
mkdir -p "$LOG" "$T/fix-src"; : > "$LOG/summary.txt"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
swap_in() { cp "$1/PrintObject.cpp" "$LIB/PrintObject.cpp"; touch "$LIB/PrintObject.cpp"; }
cp "$LIB/PrintObject.cpp" "$T/fix-src/PrintObject.cpp"
grep -q support_walls_between_regions "$T/fix-src/PrintObject.cpp" || { S "fix sources missing the step"; exit 1; }
! grep -q support_walls_between_regions "$T/master-src/PrintObject.cpp" || { S "master-src is not master"; exit 1; }
while read -r f; do [ -e "$f" ] && touch "$f"; done < "$T/touch.txt"

# 1. Incremental build at the fix head.
cmake --build "$B" -j8 > "$LOG/build-fix.log" 2>&1 || { S "build (fix) FAILED"; tail -80 "$LOG/build-fix.log"; exit 1; }
S "build (fix) ok"
"$TEST" "[Multi]" > "$LOG/multi-fix.log" 2>&1; S "[Multi] (fix) rc=$? $(tail -3 "$LOG/multi-fix.log" | tr '\n' ' ')"
"$TEST" "[Shells]" -s > "$LOG/shells-fix.log" 2>&1; S "[Shells] (fix) rc=$? $(tail -3 "$LOG/shells-fix.log" | tr '\n' ' ')"

# 2. Master PrintObject.cpp: [Multi] must fail only in the reproducer.
swap_in "$T/master-src"
cmake --build "$B" -j8 --target fff_print_tests > "$LOG/build-master.log" 2>&1 \
  || { S "build (master) FAILED"; tail -60 "$LOG/build-master.log"; swap_in "$T/fix-src"; exit 1; }
"$TEST" "[Multi]" > "$LOG/multi-master.log" 2>&1; S "[Multi] (master) rc=$? $(tail -3 "$LOG/multi-master.log" | tr '\n' ' ')"
"$TEST" "[Shells]" -s > "$LOG/shells-master.log" 2>&1; S "[Shells] (master) rc=$? $(tail -3 "$LOG/shells-master.log" | tr '\n' ' ')"
grep -E '^[^ ].*FAILED|^-{10,}$' -A2 "$LOG/multi-master.log" | grep -vE '^-+$|^--$' | head -40 >> "$LOG/summary.txt"

# 3. Back to the fix, full ctest.
swap_in "$T/fix-src"
cmake --build "$B" -j8 > "$LOG/build-restore.log" 2>&1 || { S "rebuild (fix restored) FAILED"; exit 1; }
S "rebuild (fix restored) ok"
"$TEST" "[Multi]" > "$LOG/multi-fix-restored.log" 2>&1; S "[Multi] (fix restored) rc=$? $(tail -2 "$LOG/multi-fix-restored.log" | tr '\n' ' ')"
ctest --test-dir "$B" -j4 --output-on-failure > "$LOG/ctest.log" 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest.log")"
grep -E '^[[:space:]]*[0-9]+ - ' "$LOG/ctest.log" | while read -r l; do S "  failed: $l"; done
S "==> Done."

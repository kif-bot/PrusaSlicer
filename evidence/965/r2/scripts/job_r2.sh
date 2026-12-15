#!/bin/bash
# #965 round 2: the merge-result build of the PR head (master merged in), run from the root of the
# tree at that head, with the build tree of the earlier jobs at /build (named cache).
# 1. Touch the files changed since the tree last built (e965/r2_touch.txt) and build everything.
# 2. Run the new test cases one by one.
# 3. Full ctest (-j4, 1800 s per suite). Suites that time out are rerun alone with 5400 s.
# 4. The issue cases on the head (scripts as in evidence/965).
set -u
JOBS=${JOBS:-8}
B=/build; O=e965/out/r2; mkdir -p "$O"
HOME=$PWD/$O/home; mkdir -p "$HOME"; export HOME
while read -r f; do touch "$f"; done < e965/r2_touch.txt
while read -r f; do sha256sum "$f"; done < e965/files_r2.txt | sed 's|  .*/|  |' > "$O/files.sha256"
grep -E '^CMAKE_BUILD_TYPE' $B/CMakeCache.txt > "$O/build_type.txt"
cmake --build $B -j"$JOBS" > "$O/build.log" 2>&1 || { echo "build failed"; grep -B2 -A12 -m3 'error' "$O/build.log" | head -80; exit 1; }
grep -cE '^\[[0-9]+/[0-9]+\] Building' "$O/build.log" > "$O/compiled_units.txt"
run_tests() {  # <test binary> <list>
  local T; T=$(find $B -name "$1" -type f -perm -u+x | head -1)
  while read -r name; do
    timeout 1800 "$T" "$name" --reporter compact > "$O/test.log.tmp" 2>&1
    echo "exit $? | $1 | $name" >> "$O/tests.txt"
    { echo "=== $1 | $name"; cat "$O/test.log.tmp"; } >> "$O/tests.log"
  done < "$2"
  rm -f "$O/test.log.tmp"
}
run_tests slic3r-app-cli-tests e965/cli_tests.txt
run_tests slic3r-shared-tests e965/shared_tests.txt
(cd $B && SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 timeout 7200 ctest -j4 --timeout 1800 --output-on-failure) > "$O/ctest.log" 2>&1
echo "ctest exit $?" >> "$O/ctest.log"
TIMED_OUT=$(grep -oE '[0-9]+ - [A-Za-z0-9_-]+ \(Timeout\)' "$O/ctest.log" | awk '{print $3}' | paste -sd'|')
if [ -n "$TIMED_OUT" ]; then
  (cd $B && SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 timeout 12000 ctest -j2 --timeout 5400 --output-on-failure -R "^($TIMED_OUT)\$") > "$O/ctest_rerun.log" 2>&1
  echo "ctest exit $?" >> "$O/ctest_rerun.log"
fi
(cd e965 && bash repro30.sh $B/src/slic3r-app-launcher/slic3r-app-launcher out/r2/repro) > "$O/repro.log" 2>&1
echo "==> job_r2 done"

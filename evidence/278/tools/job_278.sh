#!/bin/bash
# #278: the new tests and a corpus subset without the fix, the same with it, then the full build and ctest.
# The workdir holds the PR head; the fix is reverted and re-applied from e33/fix278.patch.
# Each state builds the algorithms tests and the launcher into the same build tree; the corpus G-code
# of both states is compared with the export time / version line left out (scripts/cmp278.py).
set -u
JOBS=${JOBS:-8}
PREFIX=${PREFIX:?deps prefix}
O=e33/out278; mkdir -p $O
cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PREFIX" -DSLIC3R_BUILD_TESTS=ON > $O/cfg.log 2>&1 || { echo "configure failed"; tail -50 $O/cfg.log; exit 1; }
state() { # build, test and slice the corpus in the current source state
  local s=$1 t0=$SECONDS
  cmake --build /build -j"$JOBS" --target slic3r-biz-algorithms-tests slic3r-app-launcher > $O/build_$s.log 2>&1 || { echo "build $s failed"; tail -60 $O/build_$s.log; exit 1; }
  local T L; T=$(find /build -name slic3r-biz-algorithms-tests -type f | head -1); L=$(find /build -name slic3r-app-launcher -type f -perm -u+x | head -1)
  "$T" "[algorithms-clipper-utils]" --durations yes > $O/tests_$s.log 2>&1; echo "exit=$?" >> $O/tests_$s.log
  echo "$s: tests $(tail -1 $O/tests_$s.log), build+tests $((SECONDS - t0)) s"
  sha256sum "$L" > $O/launcher_$s.sha256
  (cd e33 && bash scripts/corpus278.sh "$L" out278/corpus_$s) > $O/corpus_$s.log 2>&1
  echo "$s: corpus $(grep -c FAILED $O/corpus_$s.log) failed, $(tail -1 $O/corpus_$s.log), total $((SECONDS - t0)) s"
}
free -g > $O/mem_start.txt
patch -R -p1 < e33/fix278.patch > $O/patch_revert.log 2>&1 || { echo "revert failed"; cat $O/patch_revert.log; exit 1; }
! grep -q "if (out.size() < 3)" src/slic3r-biz-algorithms/src/Slic3r/Biz/Algorithms/ClipperUtils.cpp || { echo "fix still present"; exit 1; }
state before
patch -p1 < e33/fix278.patch > $O/patch_apply.log 2>&1 || { echo "apply failed"; cat $O/patch_apply.log; exit 1; }
grep -n "if (out.size() < 3)" src/slic3r-biz-algorithms/src/Slic3r/Biz/Algorithms/ClipperUtils.cpp > $O/fix_present.txt || { echo "fix not present"; exit 1; }
state after
python3 -B e33/scripts/cmp278.py $O/corpus_before $O/corpus_after e33/scripts/cases278.txt > $O/compare.jsonl; echo "compare exit=$?"
tail -1 $O/compare.jsonl
cmake --build /build -j"$JOBS" > $O/build_all.log 2>&1 || { echo "full build failed"; tail -80 $O/build_all.log; exit 1; }
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir /build -j4 --output-on-failure > $O/ctest.log 2>&1; echo "ctest exit=$?" >> $O/ctest.log
tail -5 $O/ctest.log
echo "==> job_278 done"

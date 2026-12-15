#!/bin/bash
# #248 (PR #978) after merging master: incremental build, full ctest, then [Emboss], [SVG] and the NSVGUtils test file.
# Usage: run.sh MODE [rerun]
set -u
MODE=${1:-mr}; E=evidence-248mr; B=build; R=$E/$MODE; mkdir -p $R
T=$B/src/slic3r-shared/slic3r-shared-tests
L=$B/tests/libslic3r/libslic3r_tests
if [ "${2:-}" != rerun ]; then
  cmake -S . -B $B > $R/configure.log 2>&1; echo "configure-exit $?"
  cmake --build $B -j8 > $R/build.log 2>&1; rc=$?; echo "build-exit $rc"
  if [ $rc -ne 0 ]; then grep -m20 -B2 -A8 "error" $R/build.log; exit 1; fi
  ctest --test-dir $B -j4 --output-on-failure > $R/ctest.txt 2>&1; echo "ctest-exit $?"; tail -15 $R/ctest.txt
else
  ctest --test-dir $B -j4 --rerun-failed --output-on-failure > $R/ctest-rerun.txt 2>&1; echo "ctest-rerun-exit $?"; tail -15 $R/ctest-rerun.txt
fi
res() { tail -3 "$1" | grep -m1 'passed\|failed'; }
$T -# "[#NSVGUtilsTests]" --durations yes > $R/nsvgutils-tests.txt 2>&1; echo "nsvgutils-exit $? $(res $R/nsvgutils-tests.txt)"
$T "[SVG]" > $R/tag-svg-shared.txt 2>&1; echo "svg-shared-exit $? $(res $R/tag-svg-shared.txt)"
$T "[Emboss]" > $R/tag-emboss-shared.txt 2>&1; echo "emboss-shared-exit $? $(res $R/tag-emboss-shared.txt)"
$L "[Emboss]" > $R/tag-emboss-libslic3r.txt 2>&1; echo "emboss-lib-exit $? $(res $R/tag-emboss-libslic3r.txt)"
echo "==> JOB DONE"

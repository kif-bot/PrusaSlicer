#!/bin/bash
# #251 (PR #983) after merging master: incremental build, full ctest, then the PR's tests and [3mf].
# Usage: run.sh MODE [rerun]
set -u
MODE=${1:-mr}; E=evidence-251mr; B=build; R=$E/$MODE; mkdir -p $R
if [ "${2:-}" != rerun ]; then
  cmake -S . -B $B > $R/configure.log 2>&1; echo "configure-exit $?"
  cmake --build $B -j8 > $R/build.log 2>&1; rc=$?; echo "build-exit $rc"
  if [ $rc -ne 0 ]; then grep -m20 -B2 -A8 "error" $R/build.log; exit 1; fi
  ctest --test-dir $B -j4 --output-on-failure > $R/ctest.txt 2>&1; echo "ctest-exit $?"; tail -15 $R/ctest.txt
else
  ctest --test-dir $B -j4 --rerun-failed --output-on-failure > $R/ctest-rerun.txt 2>&1; echo "ctest-rerun-exit $?"; tail -15 $R/ctest-rerun.txt
fi
CG=$(find $B -name slic3r-biz-cgal-algorithms-tests -type f -perm -u+x | head -1)
SH=$(find $B -name slic3r-shared-tests -type f -perm -u+x | head -1)
L=$B/tests/libslic3r/libslic3r_tests
res() { tail -3 "$1" | grep -m1 'passed\|failed'; }
(cd src/slic3r-biz-cgal-algorithms && ../../$CG "[MergeObjectVolumes],[MeshBoolean]" --durations yes > ../../$R/cgal-tests.txt 2>&1); echo "cgal-exit $? $(res $R/cgal-tests.txt)"
(cd src/slic3r-shared && ../../$SH "[MeshExportLogic]" --durations yes > ../../$R/meshexport-tests.txt 2>&1); echo "meshexport-exit $? $(res $R/meshexport-tests.txt)"
(cd src/slic3r-shared && ../../$SH "[3mf]" > ../../$R/tag-3mf-shared.txt 2>&1); echo "3mf-shared-exit $? $(res $R/tag-3mf-shared.txt)"
$L "[3mf]" > $R/tag-3mf-libslic3r.txt 2>&1; echo "3mf-lib-exit $? $(res $R/tag-3mf-libslic3r.txt)"
echo "==> JOB DONE"

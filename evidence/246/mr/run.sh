#!/bin/bash
# #246 (PR #981) after merging master: incremental build, full ctest, then the tagged tests and the units-choice test file.
# Usage: run.sh MODE [rerun]
set -u
MODE=${1:-mr}; E=evidence-246mr; B=build; R=$E/$MODE; mkdir -p $R
if [ "${2:-}" != rerun ]; then
  cmake -S . -B $B > $R/configure.log 2>&1; echo "configure-exit $?"
  cmake --build $B -j8 > $R/build.log 2>&1; rc=$?; echo "build-exit $rc"
  if [ $rc -ne 0 ]; then grep -m20 -B2 -A8 "error" $R/build.log; exit 1; fi
  ctest --test-dir $B -j4 --output-on-failure > $R/ctest.txt 2>&1; echo "ctest-exit $?"; tail -15 $R/ctest.txt
else
  ctest --test-dir $B -j4 --rerun-failed --output-on-failure > $R/ctest-rerun.txt 2>&1; echo "ctest-rerun-exit $?"; tail -15 $R/ctest-rerun.txt
fi
# tagged runs: every test binary, from its ctest working directory; skip binaries without matches
run_tag() {
  local tag="$1" name="$2" extra="${3:-}"
  for exe in $(find $B -type f -perm -u+x -name '*tests*' | sort); do
    wd=$(ctest --test-dir $B -N -V 2>/dev/null | grep -A3 "$(basename $exe)" | grep -m1 "Working Directory" | sed 's/.*Working Directory: //')
    [ -z "$wd" ] && wd=.
    out=$R/tag-$name-$(basename $exe).txt
    (cd "$wd" && $OLDPWD/$exe $extra "$tag" --durations yes > $OLDPWD/$out 2>&1); rc=$?
    if grep -q "No test cases matched\|without a display" $out; then rm -f $out; continue; fi
    echo "tag $tag $(basename $exe) exit $rc: $(tail -3 $out | grep -m1 'passed\|failed')"
  done
}
run_tag '[LengthUnit]' LengthUnit
run_tag '[FileOpen]' FileOpen
run_tag '[3mf]' 3mf
run_tag '[Painting]' Painting
run_tag '[#UnitsChoiceTests]' UnitsChoiceTests -#
echo "==> JOB DONE"

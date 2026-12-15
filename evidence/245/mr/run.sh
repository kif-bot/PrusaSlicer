#!/bin/bash
# #245 (PR #977) after merging master: incremental build, full ctest, then the tagged tests.
# MODE: run label (e.g. mr, rerun). RERUN=1 only reruns ctest failures.
set -u
MODE=${1:-mr}; E=evidence-245mr; B=build; R=$E/$MODE; mkdir -p $R
if [ "${2:-}" != rerun ]; then
  cmake -S . -B $B > $R/configure.log 2>&1; echo "configure-exit $?"
  cmake --build $B -j8 > $R/build.log 2>&1; rc=$?; echo "build-exit $rc"
  if [ $rc -ne 0 ]; then grep -m20 -B2 -A8 "error" $R/build.log; exit 1; fi
  ctest --test-dir $B -j4 --output-on-failure > $R/ctest.txt 2>&1; echo "ctest-exit $?"; tail -15 $R/ctest.txt
else
  ctest --test-dir $B -j4 --rerun-failed --output-on-failure > $R/ctest-rerun.txt 2>&1; echo "ctest-rerun-exit $?"; tail -15 $R/ctest-rerun.txt
fi
# tagged runs: every test binary, from its source dir (as ctest does), skip binaries without matches
for tag in '[3mf]' '[Painting]' '[FileOpen]'; do
  name=$(echo "$tag" | tr -d '[]')
  for exe in $(find $B -type f -perm -u+x -name '*tests*' | sort); do
    wd=$(ctest --test-dir $B -N -V 2>/dev/null | grep -A3 "$(basename $exe)" | grep -m1 "Working Directory" | sed 's/.*Working Directory: //')
    [ -z "$wd" ] && wd=.
    out=$R/tag-$name-$(basename $exe).txt
    (cd "$wd" && $OLDPWD/$exe "$tag" --durations yes > $OLDPWD/$out 2>&1); rc=$?
    if grep -q "No test cases matched" $out; then rm -f $out; continue; fi
    echo "tag $tag $(basename $exe) exit $rc: $(tail -3 $out | grep -m1 'passed\|failed')"
  done
done
echo "==> JOB DONE"

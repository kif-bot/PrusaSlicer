#!/bin/bash
# #245 (PR #977) merged head: incremental build, then the [Emboss] tag on every test binary that has it.
set -u
E=evidence-245mr; B=build; R=$E/emboss; mkdir -p $R
cmake -S . -B $B > $R/configure.log 2>&1; echo "configure-exit $?"
cmake --build $B -j8 > $R/build.log 2>&1; rc=$?; echo "build-exit $rc"
if [ $rc -ne 0 ]; then grep -m20 -B2 -A8 "error" $R/build.log; exit 1; fi
tag='[Emboss]'
for exe in $(find $B -type f -perm -u+x -name '*tests*' | sort); do
  wd=$(ctest --test-dir $B -N -V 2>/dev/null | grep -A3 "$(basename $exe)" | grep -m1 "Working Directory" | sed 's/.*Working Directory: //')
  [ -z "$wd" ] && wd=.
  out=$R/tag-Emboss-$(basename $exe).txt
  (cd "$wd" && $OLDPWD/$exe "$tag" --durations yes > $OLDPWD/$out 2>&1); rc=$?
  if grep -q "No test cases matched" $out; then rm -f $out; continue; fi
  echo "tag $tag $(basename $exe) exit $rc: $(tail -3 $out | grep -m1 'passed\|failed\|skipped')"
done
echo "==> JOB DONE"

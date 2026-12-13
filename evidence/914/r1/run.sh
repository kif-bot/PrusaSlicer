#!/bin/sh
# Usage: sh evidence-914/run.sh   (in the source root, with a configured build dir "build"; evidence-914/ holds base-src/ head-src/ touch.txt head.txt)
B=build
E=evidence-914
O=$E/out
F=src/slic3r-shared/src/Slic3r/Biz/Preset/PresetInteractor.cpp
rm -rf $O; mkdir -p $O
echo "head $(cat $E/head.txt)"
# run NAME FILTER...: runs the tests under a time limit, records the exit status in the output.
run() {
  name=$1; shift
  timeout 60 $T "$@" > $O/$name.txt 2>&1; rc=$?
  echo "exit $rc" >> $O/$name.txt; echo "$name exit $rc"
}
T=$(find $B -name 'slic3r-shared-tests' -type f -perm -u+x | head -1)
# Before: PresetInteractor.cpp of the first round (a1fd4a3405), the head tests.
cp $E/base-src/PresetInteractor.cpp $F
for f in $(cat $E/touch.txt); do touch "$f"; done
cmake --build $B -j8 > $O/base-build.log 2>&1; echo "base build exit $?"
grep -c 'the selection has no such slot' $F
run base-UnsavedChangesTransfer "[UnsavedChangesTransfer]"
run base-skipped-slots "Transferred unsaved changes of a slot the full preset selection does not have are skipped"
run base-full-selection "Transferred unsaved changes apply to a full preset selection"
# After: head.
cp $E/head-src/PresetInteractor.cpp $F
touch $F
cmake --build $B -j8 > $O/head-build.log 2>&1; echo "head build exit $?"
grep -c 'the selection has no such slot' $F
run head-UnsavedChangesTransfer "[UnsavedChangesTransfer]"
timeout 1800 $T "[PresetInteractor]" > $O/head-PresetInteractor.txt 2>&1; rc=$?
echo "exit $rc" >> $O/head-PresetInteractor.txt; echo "head [PresetInteractor] exit $rc"
tail -3 $O/head-PresetInteractor.txt
ctest --test-dir $B -j4 --output-on-failure > $O/head-ctest.log 2>&1; echo "ctest exit $?"
tail -8 $O/head-ctest.log
echo "==> Done."

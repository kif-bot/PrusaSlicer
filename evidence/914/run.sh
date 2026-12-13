#!/bin/sh
# Usage: sh evidence-914/run.sh   (in the source root, with a configured build dir "build"; evidence-914/ holds base-src/ head-src/ touch.txt head.txt)
B=build
E=evidence-914
O=$E/out
F=src/slic3r-shared/src/Slic3r/Biz/Preset/PresetInteractor.cpp
rm -rf $O; mkdir -p $O
git_head=$(cat $E/head.txt); echo "head $git_head"
# Base: PresetInteractor.cpp of the base commit, the head test.
cp $E/base-src/PresetInteractor.cpp $F
for f in $(cat $E/touch.txt); do [ -e "$f" ] && touch "$f"; done
touch $F
cmake --build $B -j8 > $O/base-build.log 2>&1; echo "base build exit $?"
tail -3 $O/base-build.log
grep -c 'for (const auto& \[preset_id, state\] : m_unsaved_changes)' $F
T=$(find $B -name 'slic3r-shared-tests' -type f -perm -u+x | head -1); echo "tests binary found: $([ -n "$T" ] && echo yes)"
timeout 60 $T "[UnsavedChangesTransfer]" > $O/base-UnsavedChangesTransfer.txt 2>&1; echo "base [UnsavedChangesTransfer] exit $?"
# Head.
cp $E/head-src/PresetInteractor.cpp $F
touch $F
cmake --build $B -j8 > $O/head-build.log 2>&1; echo "head build exit $?"
tail -3 $O/head-build.log
grep -c 'for (const auto& \[preset_id, state\] : m_unsaved_changes)' $F
timeout 600 $T "[UnsavedChangesTransfer]" > $O/head-UnsavedChangesTransfer.txt 2>&1; echo "head [UnsavedChangesTransfer] exit $?"
timeout 1800 $T "[PresetInteractor]" > $O/head-PresetInteractor.txt 2>&1; echo "head [PresetInteractor] exit $?"
tail -4 $O/head-PresetInteractor.txt
ctest --test-dir $B -j4 --output-on-failure > $O/head-ctest.log 2>&1; echo "ctest exit $?"
tail -30 $O/head-ctest.log
echo "==> Done."

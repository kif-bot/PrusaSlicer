#!/bin/bash
# #278 follow-up: slice again, without and with the fix, the corpus cases that job_278.sh could not
# slice (a doubled --center; a project with no 3.0 printer), then compare the whole corpus again.
# Control: two cases sliced once more with the same (after) launcher, to show which G-code lines
# change between two exports of one binary.
set -u
JOBS=${JOBS:-8}
O=e33/out278; export ONLY="${ONLY:-b-i158-example g-i284-bin-6 g-i285-tray-rot45}"
state() {
  local s=$1 t0=$SECONDS L
  cmake --build /build -j"$JOBS" --target slic3r-app-launcher > $O/build_${s}_b.log 2>&1 || { echo "build $s failed"; tail -60 $O/build_${s}_b.log; exit 1; }
  L=$(find /build -name slic3r-app-launcher -type f -perm -u+x | head -1)
  sha256sum "$L" > $O/launcher_${s}_b.sha256
  (cd e33 && bash scripts/corpus278.sh "$L" out278/corpus_$s) > $O/corpus_${s}_b.log 2>&1
  echo "$s: $(tr '\n' ' ' < $O/corpus_${s}_b.log), $((SECONDS - t0)) s"
}
patch -R -p1 < e33/fix278.patch > $O/patch_revert_b.log 2>&1 || { echo "revert failed"; cat $O/patch_revert_b.log; exit 1; }
! grep -q "if (out.size() < 3)" src/slic3r-biz-algorithms/src/Slic3r/Biz/Algorithms/ClipperUtils.cpp || { echo "fix still present"; exit 1; }
state before
patch -p1 < e33/fix278.patch > $O/patch_apply_b.log 2>&1 || { echo "apply failed"; cat $O/patch_apply_b.log; exit 1; }
grep -q "if (out.size() < 3)" src/slic3r-biz-algorithms/src/Slic3r/Biz/Algorithms/ClipperUtils.cpp || { echo "fix not present"; exit 1; }
state after
L=$(find /build -name slic3r-app-launcher -type f -perm -u+x | head -1)
(cd e33 && ONLY="s-u-overhang-snug b-i153-overhang" bash scripts/corpus278.sh "$L" out278/corpus_repeat) > $O/corpus_repeat.log 2>&1
python3 -B e33/scripts/cmp278.py $O/corpus_after $O/corpus_repeat e33/scripts/cases278.txt s-u-overhang-snug,b-i153-overhang --raw-diff > $O/compare_repeat.jsonl; echo "repeat compare exit=$?"
python3 -B e33/scripts/cmp278.py $O/corpus_before $O/corpus_after e33/scripts/cases278.txt --raw-diff > $O/compare.jsonl; echo "compare exit=$?"
tail -1 $O/compare.jsonl
echo "==> job_278b done"

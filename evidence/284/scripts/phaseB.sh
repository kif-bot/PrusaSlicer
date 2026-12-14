#!/bin/bash
# #284 Phase B: build the fix (126bc156e6 on master 3eb457e631), seam tests, ctest, memory before/after on the bins under
# a 24 GB address-space limit, and the seam corpus with master and with the fix.
set -u
# e284/to-fix.patch: the diff from the previously built tree to the fix; fix.md5: the source files of the fix.
cd "$(dirname "$0")/.."
B=${BUILD:-build}; D=$B/src/slic3r-app-launcher; T=$B/tests/fff_print/fff_print_tests
O=e284/b1; rm -rf $O; mkdir -p $O/l
S() { echo "$*" | tee -a $O/summary.txt; }
md5sum -c --quiet tree.md5 > $O/md5-start.txt 2>&1; S "tree is the previous tested tree: rc=$?"
git apply e284/to-fix.patch > $O/apply.txt 2>&1; rc=$?; S "patch rc=$rc"
[ $rc -ne 0 ] && { S "all done (patch)"; exit 1; }
md5sum -c --quiet e284/fix.md5 > $O/md5-fix.txt 2>&1; S "tree is the fix: rc=$?"
cmake --build $B -j8 -- -k 0 > $O/build.log 2>&1; rc=$?; S "build rc=$rc"
[ $rc -ne 0 ] && { grep -m20 -B2 -A8 'error' $O/build.log > $O/build-errors.txt; S "all done (build)"; exit 1; }
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.f284
$T "[SeamGeometry]" > $O/seamgeometry.log 2>&1; S "[SeamGeometry] rc=$? $(grep -E 'test cases|All tests' $O/seamgeometry.log | tail -1)"
$T "[Seams]" > $O/seams.log 2>&1; S "[Seams] rc=$? $(grep -E 'test cases|All tests' $O/seams.log | tail -1)"
DN=$(( 300 + RANDOM % 500 )); Xvfb :$DN -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 2
DISPLAY=:$DN LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j4 --output-on-failure > $O/ctest.log 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' $O/ctest.log)"
kill $XPID
export HOME=$PWD/$O/home; mkdir -p $HOME
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
m() { local n=$1 l=$2; shift 2
  BOUNDED_SAMPLE=$O/l/$n.rss python3 -B e284/scripts/bounded.py "$n" 900 24 $O/l/$n.log -- $l "${MK3S[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode -g -o $O/$n.gcode --center 125,105 "$@" >> $O/runs.jsonl
  rm -f $O/$n.gcode; }
for mod in bin_s6 bin_s12 bin_s24 bin_s24_h40 bin_s24_h60 holes_16; do
  m master-$mod $D/slic3r-app-launcher.master e284/models/$mod.stl
  m fix-$mod $D/slic3r-app-launcher.f284 e284/models/$mod.stl
done
S "measurements done"
for v in master:master fix:f284; do
  rm -rf e284/c-${v%%:*}; bash e284/corpus.sh $D/slic3r-app-launcher.${v##*:} e284/c-${v%%:*} > $O/corpus-${v%%:*}.log 2>&1
  S "corpus ${v%%:*}: $(grep -c '"exit": 0' e284/c-${v%%:*}/runs.jsonl) exit 0, $(grep -c '"exit": [1-9]' e284/c-${v%%:*}/runs.jsonl) failed"
done
python3 -B e284/scripts/compare.py e284/c-master/g e284/c-fix/g > $O/compare.md 2>&1; S "compare rc=$?"
S "all done"

#!/bin/bash
set -u
B=build; D=$B/src/slic3r-app-launcher; L=$D/slic3r-app-launcher; J=12  # base191-launcher: master library files; pr2-launcher: this change
NEW='"SupportMaterial: Organic support avoids another object","SupportMaterial: Organic support ignores an object farther away","SupportMaterial: Moving an object invalidates the organic support of a nearby object only","SupportMaterial: Organic support has no obstacles in sequential printing","SupportMaterial: Organic support of an object with two instances ignores an obstacle next to one of them","SupportMaterial: Organic support avoids an obstacle next to all instances"'
tests() { local T=$(find $B -name fff_print_tests -type f -perm -u+x | head -1); eval $T "$NEW" 2>&1 | grep -v "^\[20" | sed -E 's#^/[^ ]*/(tests/)#\1#' | grep -E -B2 -A8 "FAILED|^test cases|^All tests"; }
echo "== r2 build"; cmake --build $B -j$J --target fff_print_tests slic3r-app-launcher > r2-build.log 2>&1 || { echo BUILD-FAIL; grep -m10 -A3 "error" r2-build.log; exit 1; }
cp -p $L $D/pr2-launcher
echo "== r2 new tests"; tests
T=$(find $B -name fff_print_tests -type f -perm -u+x | head -1)
echo "== r2 [SupportMaterial]"; $T "[SupportMaterial]" 2>&1 | tail -n 2
echo "== r2 [PrintApply]"; $T "[PrintApply]" 2>&1 | tail -n 2
echo "== master library files + master-compatible tests (red expected)"
mkdir -p keep191b; for f in $(cd base191b && find . -type f ! -name test_support_material.cpp); do mkdir -p keep191b/$(dirname $f); cp -p $f keep191b/$f; cp base191b/$f $f; touch $f; done
cp -p tests/fff_print/test_support_material.cpp keep191b/; cp base191b/test_support_material.cpp tests/fff_print/; touch tests/fff_print/test_support_material.cpp
cmake --build $B -j$J --target fff_print_tests > r2-build-base.log 2>&1 || { echo BASE-BUILD-FAIL; grep -m10 -A3 "error" r2-build-base.log; }
tests
echo "== restore"; (cd keep191b && find . -type f ! -name test_support_material.cpp) | while read f; do cp keep191b/$f $f; touch $f; done; cp keep191b/test_support_material.cpp tests/fff_print/; touch tests/fff_print/test_support_material.cpp
cmake --build $B -j$J --target fff_print_tests slic3r-app-launcher > r2-build-restore.log 2>&1 && echo RESTORED
P=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --support-material everywhere --support-material-style organic)
meas() { local n=$(basename ${3%.*})-$2-$4 o=out191r2/time; mkdir -p $o; export HOME=$PWD/$o/home-$n; mkdir -p $HOME
  python3 ev25/tm.py $o/$n.time $o/$n.log "$1" "${P[@]}" --export-gcode "$3" --output $o/$n.gcode
  echo "GRID $n rc=$? wall_s,maxrss_kb=$(tail -1 $o/$n.time)"; }
for r in 1 2 3 4 5; do for m in g5c g5o g5i g10i g10o g4s; do
  if [ $((r % 2)) = 1 ]; then meas $D/base191-launcher base ev25/grid/$m.3mf $r; meas $D/pr2-launcher pr ev25/grid/$m.3mf $r
  else meas $D/pr2-launcher pr ev25/grid/$m.3mf $r; meas $D/base191-launcher base ev25/grid/$m.3mf $r; fi; done; done
echo "== CLI conflict warning, two instances with a block next to one"
for b in base pr; do X=$D/base191-launcher; [ $b = pr ] && X=$D/pr2-launcher
  export HOME=$PWD/out191r2/home-t2b-$b; mkdir -p $HOME; $X "${P[@]}" --export-gcode ev25/grid/t2b.3mf --output out191r2/t2b-$b.gcode > out191r2/t2b-$b.log 2>&1; echo "t2b-$b rc=$?"; grep -i "conflict" out191r2/t2b-$b.log | sed -E 's/^\[[^]]*\] //'; done
python3 ev25/runhash.py out191r2/t2b-*.gcode | awk '{print $1, $NF}'
echo DONE

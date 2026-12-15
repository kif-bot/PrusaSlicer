# #753 r1 round: the test with on-cone checks on master and fix; organic models resting on the object, bottom interface 2, gap 0 and 0.2, master vs fix.
set -u; B=/c/build; R=/c/r753; D=$B/src/slic3r-app-launcher; F=src/libslic3r/src/libslic3r/Support/OrganicSupport.cpp; rm -f $R/DONEc
T='SupportMaterial: Organic support dropped down onto a slope has its bottom contact at its own layer'
bld() { cmake --build $B -j4 --target fff_print_tests > $R/$1.log 2>&1 || { echo "BUILD-FAIL $1"; grep -m10 -A5 error $R/$1.log; touch $R/DONEc; exit 1; }; }
echo "== fix"; cp swap753/org.fix $F; bld cfix
$B/tests/fff_print/fff_print_tests "$T" > $R/t2-fix.txt 2>&1; grep -E 'E753|test cases|assertions|All tests' $R/t2-fix.txt
echo "== master"; cp swap753/org.master $F; bld cmaster
$B/tests/fff_print/fff_print_tests "$T" > $R/t2-master.txt 2>&1; grep -E 'E753|test cases|assertions|FAILED' $R/t2-master.txt
cp swap753/org.fix $F; touch $F
echo "== models"; O=$R/m2; rm -rf $O; mkdir -p $O
for v in base753 fix753; do for g in 0 0.2; do for m in U_overhang overhang roof_on_block frog_legs extruder_idler A_upsidedown; do
  bash ev25/slice.sh $D/s-$v $O ev25/std/$m.obj $m-g$g-$v --support-material everywhere --support-material-style organic --support-material-interface-layers 2 --support-material-bottom-interface-layers 2 --support-material-contact-distance $g --support-material-bottom-contact-distance $g --brim-width 5 --brim-type outer_only &
done; wait; done; done
for g in 0 0.2; do for m in U_overhang overhang roof_on_block frog_legs extruder_idler A_upsidedown; do
  echo "--- $m gap $g"; python3 -B ev25/gdiff.py $O/$m-g$g-base753.gcode $O/$m-g$g-fix753.gcode --max 6 2>&1 | tail -n 9
done; done
touch $R/DONEc

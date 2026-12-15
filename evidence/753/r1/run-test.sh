# #753 r1 round: the final test on fix and master, [SupportMaterial] with the fix.
set -u; B=/c/build; R=/c/r753; F=src/libslic3r/src/libslic3r/Support/OrganicSupport.cpp; rm -f $R/DONEd
T='SupportMaterial: Organic support dropped down onto a slope has its bottom contact at its own layer'
bld() { cmake --build $B -j4 --target fff_print_tests > $R/$1.log 2>&1 || { echo "BUILD-FAIL $1"; grep -m10 -A5 error $R/$1.log; touch $R/DONEd; exit 1; }; }
echo "== fix"; cp swap753/org.fix $F; bld dfix
$B/tests/fff_print/fff_print_tests "$T" > $R/t3-fix.txt 2>&1; tail -n 3 $R/t3-fix.txt
$B/tests/fff_print/fff_print_tests '[SupportMaterial]' > $R/t3-sm.txt 2>&1; tail -n 3 $R/t3-sm.txt
echo "== master"; cp swap753/org.master $F; bld dmaster
$B/tests/fff_print/fff_print_tests "$T" > $R/t3-master.txt 2>&1; grep -A3 'expansion' $R/t3-master.txt | grep -E '==|>|print_z'; tail -n 4 $R/t3-master.txt
cp swap753/org.fix $F; touch $F; bld dfix2; touch $R/DONEd

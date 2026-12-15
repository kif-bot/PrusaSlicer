# #753: tests with the fix, the new test on master, organic corpus base vs fix, ctest.
set -u; B=/c/build; R=/c/r753; D=$B/src/slic3r-app-launcher; F=src/libslic3r/src/libslic3r/Support/OrganicSupport.cpp; mkdir -p $R; rm -f $R/DONEb
T='SupportMaterial: Organic support dropped down onto a slope has its bottom contact at its own layer'
bld() { cmake --build $B -j4 --target fff_print_tests slic3r-app-launcher > $R/$1.log 2>&1 || { echo "BUILD-FAIL $1"; grep -m10 -A5 error $R/$1.log; touch $R/DONEb; exit 1; }; }
echo "== fix"; cp swap753/org.fix $F; bld bfix
$B/tests/fff_print/fff_print_tests "$T" > $R/t-fix.txt 2>&1; tail -n 3 $R/t-fix.txt
$B/tests/fff_print/fff_print_tests '[SupportMaterial]' > $R/t-sm.txt 2>&1; tail -n 3 $R/t-sm.txt
cp $D/slic3r-app-launcher $D/s-fix753
echo "== master"; cp swap753/org.master $F; bld bmaster
$B/tests/fff_print/fff_print_tests "$T" > $R/t-master.txt 2>&1; grep -c FAILED $R/t-master.txt; tail -n 4 $R/t-master.txt
cp $D/slic3r-app-launcher $D/s-base753
echo "== restore"; cp swap753/org.fix $F; bld bfix2
echo "== corpus"; for v in base753 fix753; do for k in 1 2; do rm -rf $R/c-$v-$k; bash ev25/corpus.sh $D/s-$v $R/c-$v-$k > /dev/null; bash ev25/e20.sh $D/s-$v $R/c-$v-$k > /dev/null; (cd $R/c-$v-$k && python3 -B $OLDPWD/ev25/runhash.py *.gcode) > $R/h-$v-$k.txt; done; done
echo "== ctest"; cmake --build $B -j4 > $R/ball.log 2>&1 || echo BUILD-ALL-FAIL
(cd $B && ctest -j4 --output-on-failure > $R/ctest.txt 2>&1); grep -E 'tests passed|tests failed|\*\*\*Failed' $R/ctest.txt | tail -n 6
touch $R/DONEb

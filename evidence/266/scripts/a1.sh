#!/bin/bash
# #923 A1, second job. The test file of the A1 commit (fixed z-hop 0 test, the new test of the reported position),
# incremental build; the tests on A1, on the GCode.cpp of 63299bf063 and on A1 without the position update of
# placeholder_parser_process() (nohandle-a1); the whole ctest; the corpus master vs A1 and 63299bf063 vs A1 and the
# multi-extruder sequential cases, with the launchers saved next to the built one.
set -u
cd "$(dirname "$0")/.."
B=build; LIB=src/libslic3r/src/libslic3r; TF=tests/fff_print/test_cancel_object.cpp
D=$B/src/slic3r-app-launcher
LOG=e266/logs-a1v3; rm -rf $LOG; mkdir -p $LOG
T=$B/tests/fff_print/fff_print_tests
T266="Sequential print runs the between objects G-code before the travel to the next object"
TPOS="Sequential print travels to the next object from the position the between objects G-code reports"
TREP="Sequential print does not repeat the move to the next object which the between objects G-code reports"
TZ0="Sequential print without a z-hop runs the between objects G-code at the clearing height"
S() { echo "$*" | tee -a $LOG/summary.txt; }
run() { local v=$1 n=$2; shift 2
  $T "$@" > $LOG/$n-$v.log 2>&1; S "$n $v rc=$? $(grep -E 'test cases|All tests' $LOG/$n-$v.log | tail -1)"; }
cp e266/a1v3-src/test_cancel_object.cpp $TF; touch $TF
md5sum -c --quiet e266/a1v3.md5 > $LOG/md5.txt 2>&1; S "tree is the A1 commit: rc=$?"
cmake --build $B -j8 > $LOG/build-a1.log 2>&1; S "build a1 rc=$?"
cp $D/slic3r-app-launcher $D/slic3r-app-launcher.a1v3
md5sum $D/slic3r-app-launcher.master $D/slic3r-app-launcher.head-r1 $D/slic3r-app-launcher.a1v3 | sed 's###' > $LOG/launchers.md5
for v in master head-r1 a1v3; do S "launcher $v: $($D/slic3r-app-launcher.$v --version 2>/dev/null | head -1)"; done
run a1 t266 "$T266"; run a1 tpos "$TPOS"; run a1 trep "$TREP"; run a1 tz0 "$TZ0"; run a1 cancel "[CancelObject]"
mkdir -p e266/a1v3-keep; cp $LIB/GCode.cpp $LIB/GCode.hpp e266/a1v3-keep/
cp e266/base63-src/GCode.cpp e266/base63-src/GCode.hpp $LIB/; touch $LIB/GCode.cpp $LIB/GCode.hpp
cmake --build $B -j8 --target fff_print_tests > $LOG/build-base63.log 2>&1; S "build tests with 63299bf063 GCode rc=$?"
run base63 t266 "$T266"; run base63 tpos "$TPOS"; run base63 trep "$TREP"; run base63 tz0 "$TZ0"
cp e266/nohandle-a1-src/GCode.cpp $LIB/GCode.cpp; cp e266/a1v3-keep/GCode.hpp $LIB/GCode.hpp; touch $LIB/GCode.cpp $LIB/GCode.hpp
cmake --build $B -j8 --target fff_print_tests > $LOG/build-nohandle.log 2>&1; S "build tests nohandle-a1 rc=$?"
run nohandle tpos "$TPOS"; run nohandle trep "$TREP"
cp e266/a1v3-keep/GCode.cpp e266/a1v3-keep/GCode.hpp $LIB/; touch $LIB/GCode.cpp $LIB/GCode.hpp
cmake --build $B -j8 > $LOG/build-a1-again.log 2>&1; S "build a1 again rc=$?"
md5sum -c --quiet e266/a1v3.md5 > $LOG/md5-end.txt 2>&1; S "tree is the A1 commit again: rc=$?"
cmp -s $D/slic3r-app-launcher $D/slic3r-app-launcher.a1v3; S "launcher rebuilt identical: $?"
DN=$(( 300 + RANDOM % 500 )); Xvfb :$DN -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 2
DISPLAY=:$DN LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest a1 rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID
rm -rf e266/corpus-a1-m e266/corpus-a1-o
bash e266/corpus.sh $D/slic3r-app-launcher.master $D/slic3r-app-launcher.a1v3 e266/corpus-a1-m > $LOG/corpus-m.log 2>&1
bash e266/corpus.sh $D/slic3r-app-launcher.head-r1 $D/slic3r-app-launcher.a1v3 e266/corpus-a1-o > $LOG/corpus-o.log 2>&1
for c in corpus-a1-m corpus-a1-o; do S "$c runs rc=0 $(grep -c 'rc=0' e266/$c/runs.txt), other $(grep -vc 'rc=0' e266/$c/runs.txt); e30 exit=0 $(cat e266/$c/*-e30/runs.txt 2>/dev/null | grep -c 'exit=0')"; done
python3 -B e266/classify_a1.py e266/corpus-a1-m/master e266/corpus-a1-o/master e266/corpus-a1-m/head > $LOG/classify-a1.md 2>&1; S "classify_a1 rc=$?"
python3 -B e266/classify_a1.py e266/corpus-a1-m/master-e30 e266/corpus-a1-o/master-e30 e266/corpus-a1-m/head-e30 > $LOG/classify-a1-e30.md 2>&1; S "classify_a1 e30 rc=$?"
python3 -B e266/classify.py e266/corpus-a1-m/master e266/corpus-a1-m/head > $LOG/classify-master-a1.md 2>&1; S "classify master vs a1 rc=$?"
XL=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm SPEED @XL 0.4,0.20mm SPEED @XL 0.4" --material-profile "Prusament PLA @XL 0.4,Prusament PLA @XL 0.4" --no-wipe-tower)
M=e266/multi-a1; rm -rf $M; mkdir -p $M
for v in master head-r1 a1v3; do
  mkdir -p $M/$v
  for c in "empty:" "g92:;BETWEEN_OBJECTS
G92 E0" "park:G1 X5 Y5 F6000 ; E266_PARK"; do
    n=${c%%:*}; g=${c#*:}
    for r in ramp noramp; do
      if [ $r = ramp ]; then R=(--travel-ramping-lift --travel-max-lift 1.5 --travel-slope 3); else R=(--no-travel-ramping-lift); fi
      HOME=$M/home timeout 900 $D/slic3r-app-launcher.$v --export-gcode --binary-gcode=0 --merge --dont-arrange "${XL[@]}" --complete-objects \
        --gcode-label-objects firmware "${R[@]}" --between-objects-gcode "$g" \
        e266/models/seq_two_tools.3mf --output $M/$v/seq-xl2t-$n-$r.gcode > $M/$v/seq-xl2t-$n-$r.log 2>&1
      echo "$v $n $r rc=$?" >> $M/runs.txt
    done
  done
done
S "multi runs rc=0 $(grep -c 'rc=0' $M/runs.txt), other $(grep -vc 'rc=0' $M/runs.txt)"
python3 -B e266/classify_a1.py $M/master $M/head-r1 $M/a1v3 > $LOG/classify-a1-multi.md 2>&1; S "classify multi rc=$?"
S "all done"

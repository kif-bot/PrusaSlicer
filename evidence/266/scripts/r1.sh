#!/bin/bash
# Review round 1 of #923: build the new head, its tests and the whole ctest; the reported-position test without
# the position update of placeholder_parser_process() (nohandle, expected to fail) and on master (expected to
# fail); the prepared z-hop variant (a1, not committed); then a corpus check: old head (d115f02689) vs new head on
# the #266 corpus (expected byte-identical), and the multi-extruder sequential cases (N-4) master vs new head.
set -u
cd "$(dirname "$0")/.."
B=build; LIB=src/libslic3r/src/libslic3r; TF=tests/fff_print/test_cancel_object.cpp
LOG=e266/logs-r1; mkdir -p $LOG e266/bin
T=$B/tests/fff_print/fff_print_tests
T266="Sequential print runs the between objects G-code before the travel to the next object"
TPOS="Sequential print travels to the next object from the position the between objects G-code reports"
S() { echo "$*" | tee -a $LOG/summary.txt; }
: > $LOG/summary.txt
run() { local v=$1 n=$2; shift 2
  $T "$@" > $LOG/$n-$v.log 2>&1; S "$n $v rc=$? $(grep -E 'test cases|All tests' $LOG/$n-$v.log | tail -1)"; }
swap() { cp e266/$1-src/GCode.cpp e266/$1-src/GCode.hpp $LIB/; touch $LIB/GCode.cpp $LIB/GCode.hpp
  if [ -f e266/$1-src/test_cancel_object.cpp ]; then cp e266/$1-src/test_cancel_object.cpp $TF; touch $TF; fi; }
swap head
cmake --build $B -j8 > $LOG/build-head.log 2>&1; S "build head rc=$?"
cp $B/src/slic3r-app-launcher/slic3r-app-launcher e266/bin/launcher.head-r1
run head t266 "$T266"
run head tpos "$TPOS"
run head cancel "[CancelObject]"
Xvfb :87 -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
export DISPLAY=:87 LIBGL_ALWAYS_SOFTWARE=1
ctest --test-dir $B -j4 --output-on-failure > $LOG/ctest.log 2>&1; S "ctest head rc=$? $(grep -E 'tests passed|tests failed' $LOG/ctest.log)"
kill $XPID; unset DISPLAY
swap nohandle
cmake --build $B -j8 --target fff_print_tests > $LOG/build-nohandle.log 2>&1; S "build nohandle rc=$?"
run nohandle tpos "$TPOS"
swap a1
cmake --build $B -j8 --target fff_print_tests slic3r-app-launcher > $LOG/build-a1.log 2>&1; S "build a1 rc=$?"
cp $B/src/slic3r-app-launcher/slic3r-app-launcher e266/bin/launcher.a1
run a1 cancel "[CancelObject]"
swap master; cp e266/head-src/test_cancel_object.cpp $TF; touch $TF
cmake --build $B -j8 --target fff_print_tests > $LOG/build-master.log 2>&1; S "build master rc=$?"
run master t266 "$T266"
run master tpos "$TPOS"
swap head
cmake --build $B -j8 --target fff_print_tests slic3r-app-launcher > $LOG/build-head-again.log 2>&1; S "build head again rc=$?"
# Corpus: old head vs new head on the #266 corpus.
D=$B/src/slic3r-app-launcher
for v in head head-r1 master a1; do cp e266/bin/launcher.$v $D/slic3r-app-launcher.$v; done
rm -rf e266/corpus-r1; bash e266/corpus.sh $D/slic3r-app-launcher.head $D/slic3r-app-launcher.head-r1 e266/corpus-r1 > $LOG/corpus-r1.log 2>&1
S "corpus old head vs new head: runs rc=0 $(grep -c 'rc=0' e266/corpus-r1/runs.txt), other $(grep -vc 'rc=0' e266/corpus-r1/runs.txt)"
# Multi-extruder sequential cases (N-4), master, new head and a1.
XL=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm SPEED @XL 0.4,0.20mm SPEED @XL 0.4" --material-profile "Prusament PLA @XL 0.4,Prusament PLA @XL 0.4")
M=e266/multi; rm -rf $M; mkdir -p $M
for v in master head-r1 a1; do
  mkdir -p $M/$v
  for c in "empty:" "g92:;BETWEEN_OBJECTS
G92 E0" "park:G1 X5 Y5 F6000 ; E266_PARK"; do
    n=${c%%:*}; g=${c#*:}
    for r in ramp noramp; do
      if [ $r = ramp ]; then R=(--travel-ramping-lift --travel-max-lift 1.5 --travel-slope 3); else R=(--no-travel-ramping-lift); fi
      HOME=$M/home timeout 900 $D/slic3r-app-launcher.$v --export-gcode --binary-gcode=0 --merge --dont-arrange "${XL[@]}" --complete-objects \
        --gcode-label-objects firmware "${R[@]}" --between-objects-gcode "$g" --first-layer-temperature 230,225 --temperature 215,210 \
        e266/models/seq_two_tools.3mf --output $M/$v/seq-xl2t-$n-$r.gcode > $M/$v/seq-xl2t-$n-$r.log 2>&1
      echo "$v $n $r rc=$?" >> $M/runs.txt
    done
  done
done
S "multi runs rc=0 $(grep -c 'rc=0' $M/runs.txt), other $(grep -vc 'rc=0' $M/runs.txt)"
echo all done

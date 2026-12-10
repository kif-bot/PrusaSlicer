#!/bin/bash
# #707 evaluation of the fix build: tools, CLI reproduction and margin scan, replays of the 2.9.7
# and 3.0 dumps, the full V3 corpus run, the corpus dumps and the containment of 2.9.7's polygons.
# Usage: fixeval.sh <jobs>
set -u
J=$1
BD=build-prusaslicer3-u26
OUT=i707/out; mkdir -p $OUT
python3 i707/tools/patch_tree.py . 30 i707/tools || exit 1
SA=src/libseqarrange
cp i707/tools/seqcontain.cpp i707/tools/seqexcess.cpp $SA/src/
grep -q seqcontain $SA/CMakeLists.txt || printf '\nadd_executable(seqcontain src/seqcontain.cpp)\ntarget_include_directories(seqcontain PRIVATE include src)\ntarget_link_libraries(seqcontain PRIVATE libseqarrange z3::libz3)\nadd_executable(seqexcess src/seqexcess.cpp)\ntarget_include_directories(seqexcess PRIVATE include src)\ntarget_link_libraries(seqexcess PRIVATE libseqarrange z3::libz3)\n' >> $SA/CMakeLists.txt
ninja -C $BD -j$J slic3r-app-launcher seqreplay seqcontain seqexcess > $OUT/tools_build.log 2>&1
echo "tools build exit $?"
R=$BD/src/libseqarrange/seqreplay
B="$BD/src/slic3r-app-launcher/slic3r-app-launcher --datadir /tmp/ddfix"
. v3/tools/profiles.sh; profiles 30 c1
for n in repro96 $(cat i707/list9.txt); do
  rm -rf /tmp/yf/$n; mkdir -p /tmp/yf/$n
  if [ $n = repro96 ]; then export SEQ_DUMP=$OUT/repro; else unset SEQ_DUMP; fi
  $B --printer-profile "$P_PRINTER" --print-profile "$P_PRINT" --material-profile "$P_MATERIAL" \
    --complete-objects --fail-on-sequential-collision --export-gcode -o /tmp/yf/$n/ i707/$n.3mf > /tmp/yf/$n.log 2>&1
  e=$?
  printf "%-10s exit %s %s\n" $n $e "$(grep -o 'crash into.*' /tmp/yf/$n.log | head -1)"
done > $OUT/cli.txt
unset SEQ_DUMP
cat $OUT/cli.txt
for d in d297 d30 d297_plus23 d30_minus23; do echo "$d $($R i707/dumps/$d.txt)"; done > $OUT/replay.txt
cat $OUT/replay.txt
for d in d297 d30; do
  id=$(awk 'f&&NF==3{print $1} /^schedule/{f=1}' i707/dumps/$d.txt | tail -1)
  bash i707/tools/exp2.sh $R i707/dumps/$d.txt $id > $OUT/exp2_$d.txt
  echo "== $d"; cat $OUT/exp2_$d.txt
done
# Stability of the reproduction under noise of up to 1e-4 mm (100 units), 20 seeds per dump.
for d in d297 d30; do
  c=0; for s in $(seq 1 20); do v=$(SEQ_REPLAY_JITTER="$s 100" $R i707/dumps/$d.txt); [ "$v" != "verdict none" ] && c=$((c+1)); done
  echo "$d jitter 1e-4 mm: $c/20 conflicts"
done > $OUT/jitter.txt
cat $OUT/jitter.txt

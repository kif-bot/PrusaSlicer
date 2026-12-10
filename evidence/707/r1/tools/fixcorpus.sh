#!/bin/bash
# #707 r1: the full V3 corpus run with the r1 build, the check dumps of every layout as given, and
# the containment of the 2.9.7 decimated polygons in the 3.0 envelopes.
set -u
BD=build-prusaslicer3-u26
OUT=i707/out_r1; mkdir -p $OUT
rm -rf v3/out30r1 $OUT/c30fix
export P30="$BD/src/slic3r-app-launcher/slic3r-app-launcher --datadir /tmp/ddr1"
bash v3/tools/run30.sh v3/corpus v3/out30r1 > $OUT/run30fix.log 2>&1
echo "run30 exit $?"
. v3/tools/profiles.sh
D=$OUT/c30fix; mkdir -p $D
python3 -c 'import json; [print(l["name"], l["printer"]) for l in json.load(open("v3/corpus/layouts.json"))]' |
while read L KEY; do
  rm -rf /tmp/zf; mkdir -p /tmp/zf
  if [ "${L#issue}" != "$L" ]; then
    SEQ_DUMP=$D/$L $P30 --complete-objects --export-gcode -o /tmp/zf/ v3/corpus/$L.3mf > $D/$L.log 2>&1
  else
    profiles 30 $KEY
    SEQ_DUMP=$D/$L $P30 --printer-profile "$P_PRINTER" --print-profile "$P_PRINT" --material-profile "$P_MATERIAL" \
      --complete-objects --export-gcode -o /tmp/zf/ v3/corpus/$L.3mf > $D/$L.log 2>&1
  fi
done
X=$BD/src/libseqarrange/seqcontain
for f in i707/c297/*.0.txt; do
  L=$(basename $f .0.txt)
  echo "== $L"
  [ -s $D/$L.0.txt ] && $X $f $D/$L.0.txt 20 100 || echo "layout no 3.0 dump"
done > $OUT/contain.txt
grep -E "^==|^layout" $OUT/contain.txt | paste - -

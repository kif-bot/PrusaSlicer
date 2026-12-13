#!/bin/bash
# E32 triage, third pass on 3.0 master (53f5702a5a): height ranges with the part on the object's extruder (#277),
# and the ways to give a virtual extruder to the command line (#276).
set -u
cd "$(dirname "$0")/.."
L=build/src/slic3r-app-launcher/slic3r-app-launcher
O=e32/run3; rm -rf $O; mkdir -p $O/g $O/l $O/c; export HOME=$PWD/$O/home; mkdir -p $HOME
M=e32/models; Q=e32/run1/q
: > $O/runs.txt
run() { local n=$1; shift
  python3 -B e32/memrun.py $O/l/$n.mem 1500 -- $L --export-gcode --binary-gcode=0 "$@" --output $O/g/$n.gcode > $O/l/$n.log 2>&1
  echo "$n rc=$? $(sed -n '2,4p' $O/l/$n.mem | tr '\n' ' ')" >> $O/runs.txt; }
XL2="Prusa XL 2T 0.4, 0.4"
INDX="Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
mapfile -t AX < <(python3 -B e32/profargs.py $Q/Prusa_XL_2T_0_4__0_4_.json "$XL2" 0.20mm "Prusament PLA")
mapfile -t AI < <(python3 -B e32/profargs.py $Q/Prusa_CORE_One_INDX_8T*.json "$INDX" "0.20mm" "Prusament PLA")
# Configurations with a virtual extruder: the saved configuration of the profiles plus the key.
ve() { python3 -B - "$1" "$2" "$3" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
d["virtual_extruders"] = [{"id": int(sys.argv[3]), "kind": "fullspectrum", "color": "#80FF80",
                           "components": [{"extruder": 1, "ratio": 0.5}, {"extruder": 2, "ratio": 0.5}]}]
json.dump(d, open(sys.argv[2], "w"), indent=1)
PY
}
$L "${AX[@]}" --save $O/c/xl2t.json > $O/l/save-xl.log 2>&1; echo "save xl rc=$?" >> $O/runs.txt
$L "${AI[@]}" --save $O/c/indx.json > $O/l/save-indx.log 2>&1; echo "save indx rc=$?" >> $O/runs.txt
ve $O/c/xl2t.json $O/c/xl2t-ve.json 3; ve $O/c/indx.json $O/c/indx-ve.json 9
# Does --load keep it? Resave.
$L --load $O/c/xl2t-ve.json --save $O/c/xl2t-ve-resaved.json > $O/l/resave-xl.log 2>&1; echo "resave xl rc=$?" >> $O/runs.txt
$L "${AX[@]}" --load $O/c/xl2t-ve.json --save $O/c/xl2t-ve-resaved2.json > $O/l/resave2-xl.log 2>&1; echo "resave2 xl rc=$?" >> $O/runs.txt
# The painted boxes: A = profiles + --load of the full configuration; B = --load only.
for w in top side both; do
  run 276-xl-$w-2 "${AX[@]}" --load $O/c/xl2t-ve.json $M/painted_${w}_2.3mf
  run 276-xl-$w-3-A "${AX[@]}" --load $O/c/xl2t-ve.json $M/painted_${w}_3.3mf
  run 276-xl-$w-3-B --load $O/c/xl2t-ve.json $M/painted_${w}_3.3mf
  run 276-indx-$w-9-A "${AI[@]}" --load $O/c/indx-ve.json $M/painted_${w}_9.3mf
done
run 276-xl-unpainted "${AX[@]}" --load $O/c/xl2t-ve.json $M/box40.stl
# #277 with the ranges applied.
for n in 2 6 7 8; do
  for i in 1 2 3 4 5; do run 277-r$n-wt-$i "${AI[@]}" $M/ranges_$n.3mf; [ $n = 2 ] && [ $i = 2 ] && break; done
  for i in 1 2; do run 277-r$n-nowt-$i "${AI[@]}" --no-wipe-tower $M/ranges_$n.3mf; done
done
echo all done >> $O/runs.txt

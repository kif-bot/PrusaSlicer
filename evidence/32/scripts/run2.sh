#!/bin/bash
# E32 triage runs on 3.0 master (53f5702a5a), second pass: #274 with the fixed profile arguments, #276 painted box with
# the profiles given (the 3MF has no printer) and a virtual extruder loaded from a JSON, #277 memory by memrun.py.
set -u
cd "$(dirname "$0")/.."
L=build/src/slic3r-app-launcher/slic3r-app-launcher
O=e32/run2; rm -rf $O; mkdir -p $O/g $O/l; export HOME=$PWD/$O/home; mkdir -p $HOME
M=e32/models; Q=e32/run1/q
: > $O/runs.txt
run() { local n=$1; shift
  python3 -B e32/memrun.py $O/l/$n.mem 1500 -- $L --export-gcode --binary-gcode=0 "$@" --output $O/g/$n.gcode > $O/l/$n.log 2>&1
  echo "$n rc=$? $(sed -n '2,4p' $O/l/$n.mem | tr '\n' ' ')" >> $O/runs.txt; }
XL2="Prusa XL 2T 0.4, 0.4"; MMU="Prusa MK4S MMU3 0.4"
INDX="Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
mapfile -t AX < <(python3 -B e32/profargs.py $Q/Prusa_XL_2T_0_4__0_4_.json "$XL2" 0.20mm "Prusament PLA")
mapfile -t AM < <(python3 -B e32/profargs.py $Q/Prusa_MK4S_MMU3_0_4_.json "$MMU" "0.20mm SPEED" "Prusament PLA" 5)
mapfile -t AI < <(python3 -B e32/profargs.py $Q/Prusa_CORE_One_INDX_8T*.json "$INDX" "0.20mm" "Prusament PLA")
for a in AX AM AI; do declare -n r=$a; printf '%s|' "${r[@]}" >> $O/runs.txt; echo >> $O/runs.txt; done
# #274
for case in "default:" "print8:--max-volumetric-speed 8 --filament-max-volumetric-speed 0" \
            "fil8:--max-volumetric-speed 0 --filament-max-volumetric-speed 8" "both8:--max-volumetric-speed 8 --filament-max-volumetric-speed 8"; do
  n=${case%%:*}; x=(${case#*:})
  run 274-xl2t-$n "${AX[@]}" "${x[@]}" $M/two_tools.3mf
  run 274-mmu3-$n "${AM[@]}" "${x[@]}" $M/two_tools.3mf
done
# #276: the virtual extruder 3 = 50 % tool 1 + 50 % tool 2, only this key in the loaded JSON.
python3 -B -c '
import json
json.dump({"virtual_extruders": [{"id": 3, "kind": "fullspectrum", "color": "#80FF80",
          "components": [{"extruder": 1, "ratio": 0.5}, {"extruder": 2, "ratio": 0.5}]}]}, open("'$O'/ve.json", "w"))'
run 276-unpainted "${AX[@]}" --load $O/ve.json $M/box40.stl
for w in top side both; do for s in 2 3; do run 276-$w-$s "${AX[@]}" --load $O/ve.json $M/painted_${w}_$s.3mf; done; done
# #277
for n in 2 6 7 8; do
  for i in 1 2 3 4 5; do run 277-r$n-wt-$i "${AI[@]}" $M/ranges_$n.3mf; [ $n = 2 ] && [ $i = 2 ] && break; done
  for i in 1 2; do run 277-r$n-nowt-$i "${AI[@]}" --no-wipe-tower $M/ranges_$n.3mf; done
done
echo all done >> $O/runs.txt

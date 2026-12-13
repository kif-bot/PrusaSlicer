#!/bin/bash
# #277 reproduction of the rebuilt head (25 runs of each height range model, INDX 8T with the 25 value matrix of the
# defaults and the wipe tower), and the corpus: bundled multi-tool profiles, master vs head G-code.
set -u
cd "$(dirname "$0")/.."
O=e277/repro2; rm -rf $O; mkdir -p $O/g $O/l $O/c; export HOME=$PWD/$O/home; mkdir -p $HOME
M=e32/models; Q=e32/run1/q
D=build/src/slic3r-app-launcher; cp e277/launcher.head $D/slic3r-app-launcher.head277
declare -A BIN=([master]=$D/slic3r-app-launcher.master [head]=$D/slic3r-app-launcher.head277)
INDX="Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
XL2="Prusa XL 2T 0.4, 0.4"; XL5="Prusa XL 5T 0.4, 0.4, 0.4, 0.4, 0.4"; MMU="Prusa MK4S MMU3 0.4"
mapfile -t AI < <(python3 -B e32/profargs.py $Q/Prusa_CORE_One_INDX_8T*.json "$INDX" "0.20mm" "Prusament PLA")
mapfile -t AX < <(python3 -B e32/profargs.py $Q/Prusa_XL_2T_0_4__0_4_.json "$XL2" 0.20mm "Prusament PLA")
mapfile -t AM < <(python3 -B e32/profargs.py $Q/Prusa_MK4S_MMU3_0_4_.json "$MMU" "0.20mm SPEED" "Prusament PLA" 5)
${BIN[master]} --query-print-tool-filament-profiles --printer-profile "$XL5" --output $O/xl5.json > $O/l/q-xl5.log 2>&1
mapfile -t A5 < <(python3 -B e32/profargs.py $O/xl5.json "$XL5" 0.20mm "Prusament PLA")
# The saved configurations of the INDX and the MMU3 with a changed matrix: a correct 8x8 matrix for the INDX (0 on the
# diagonal, 140 elsewhere: the default value), a custom 5x5 matrix for the MMU3.
${BIN[master]} "${AI[@]}" --save $O/c/indx.json > $O/l/save-indx.log 2>&1
${BIN[master]} "${AM[@]}" --save $O/c/mmu3.json > $O/l/save-mmu3.log 2>&1
python3 -B - $O/c <<'PY'
import json, sys
c = sys.argv[1]
d = json.load(open(c + '/indx.json'))
d['configuration']['project_settings']['wiping_volumes_matrix'] = [0. if i == j else 140. for i in range(8) for j in range(8)]
json.dump(d, open(c + '/indx8x8.json', 'w'))
d = json.load(open(c + '/mmu3.json'))
d['configuration']['project_settings']['wiping_volumes_matrix'] = [0. if i == j else 100. + 10 * i + j for i in range(5) for j in range(5)]
d['configuration']['project_settings']['wiping_volumes_use_custom_matrix'] = True
json.dump(d, open(c + '/mmu3custom.json', 'w'))
PY
for a in AI AX AM A5; do declare -n r=$a; printf '%s|' "${r[@]}" >> $O/args.txt; echo >> $O/args.txt; done
run() { local b=$1 n=$2; shift 2
  python3 -B e277/memrun.py $O/l/$b-$n.mem 600 --kill-above 3000000 -- ${BIN[$b]} --loglevel=2 --export-gcode --binary-gcode=0 "$@" --output $O/g/$b-$n.gcode > $O/l/$b-$n.log 2>&1
  local rc=$?
  local an="no gcode"; [ -s $O/g/$b-$n.gcode ] && an=$(python3 -B e277/gc277.py $O/g/$b-$n.gcode)
  echo "$b $n rc=$rc $(sed -n '2,5p' $O/l/$b-$n.mem | tr '\n' ' ') warn=$(grep -c 'wiping volumes matrix has' $O/l/$b-$n.log) diag=$(grep -c E277 $O/l/$b-$n.log) $an" >> $O/runs.txt; }
for i in $(seq 1 25); do for n in 6 7; do
  run head r$n-$i "${AI[@]}" --wipe-tower $M/ranges_$n.3mf
  [ $i -eq 1 ] || rm -f $O/g/head-r$n-$i.gcode
done; done
echo "repro done" >> $O/runs.txt
for b in master head; do
  run $b c-xl2t "${AX[@]}" $M/two_tools.3mf
  run $b c-xl5t "${A5[@]}" $M/five_tools.3mf
  run $b c-mmu3 "${AM[@]}" --wipe-tower $M/five_tools.3mf
  run $b c-mmu3-custom-A "${AM[@]}" --wipe-tower --load $O/c/mmu3custom.json $M/five_tools.3mf
  run $b c-mmu3-custom-B --wipe-tower --load $O/c/mmu3custom.json $M/five_tools.3mf
  run $b c-indx8x8-r6-A "${AI[@]}" --wipe-tower --load $O/c/indx8x8.json $M/ranges_6.3mf
  run $b c-indx8x8-r6-B --wipe-tower --load $O/c/indx8x8.json $M/ranges_6.3mf
  run $b c-indx8x8-r8-B --wipe-tower --load $O/c/indx8x8.json $M/ranges_8.3mf
  run $b c-indx-notower "${AI[@]}" $M/ranges_8.3mf
done
for c in c-xl2t c-xl5t c-mmu3 c-mmu3-custom-A c-mmu3-custom-B c-indx8x8-r6-A c-indx8x8-r6-B c-indx8x8-r8-B c-indx-notower; do
  hm=$(grep "^master $c " $O/runs.txt | grep -o '"sha256": "[0-9a-f]*"'); hh=$(grep "^head $c " $O/runs.txt | grep -o '"sha256": "[0-9a-f]*"')
  if [ -n "$hm" ] && [ "$hm" = "$hh" ]; then echo "$c identical" >> $O/corpus.txt; else echo "$c DIFFERENT ($hm / $hh)" >> $O/corpus.txt; fi
done
echo all done >> $O/runs.txt

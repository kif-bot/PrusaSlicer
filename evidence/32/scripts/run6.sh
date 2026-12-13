#!/bin/bash
# #277 on 3.0 master (53f5702a5a): repeat the INDX 8T height range slices with the wipe tower; a run is killed above
# 2.5 GB resident (a normal run peaks at about 1 GB), its thread stacks are taken (eu-stack) after 15 s and 25 s and at
# the kill.
set -u
cd "$(dirname "$0")/.."
L=build/src/slic3r-app-launcher/slic3r-app-launcher
O=e32/run6; rm -rf $O; mkdir -p $O/g $O/l; export HOME=$PWD/$O/home; mkdir -p $HOME
M=e32/models; Q=e32/run1/q
ST="env LD_LIBRARY_PATH=$PWD/e32/tools $PWD/e32/tools/eu-stack"
$ST --help > $O/eu-stack-help.txt 2>&1; echo "eu-stack rc=$?" > $O/runs.txt
run() { local n=$1; shift
  python3 -B e32/memrun.py $O/l/$n.mem 300 --kill-above 2500000 --stack "$ST" --stack-after 15,25 -- \
    $L --export-gcode --binary-gcode=0 "$@" --output $O/g/$n.gcode > $O/l/$n.log 2>&1
  echo "$n rc=$? $(sed -n '2,5p' $O/l/$n.mem | tr '\n' ' ')" >> $O/runs.txt
  rm -f $O/g/$n.gcode; }
INDX="Prusa CORE One INDX 8T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
mapfile -t AI < <(python3 -B e32/profargs.py $Q/Prusa_CORE_One_INDX_8T*.json "$INDX" "0.20mm" "Prusament PLA")
for i in $(seq 1 30); do
  for n in 6 7; do run 277-r$n-wt-$i "${AI[@]}" --wipe-tower $M/ranges_$n.3mf; done
done
echo all done >> $O/runs.txt

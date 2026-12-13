#!/bin/bash
# Multi-extruder sequential cases (N-4) of review round 1, master, new head and a1, with the saved launchers.
cd "$(dirname "$0")/.."
B=build; D=$B/src/slic3r-app-launcher
for v in master head-r1 a1; do cp e266/bin/launcher.$v $D/slic3r-app-launcher.$v; done
S() { echo "$*"; }
# Multi-extruder sequential cases (N-4), master, new head and a1.
XL=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm SPEED @XL 0.4,0.20mm SPEED @XL 0.4" --material-profile "Prusament PLA @XL 0.4,Prusament PLA @XL 0.4" --no-wipe-tower)
M=e266/multi; rm -rf $M; mkdir -p $M
for v in master head-r1 a1; do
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
echo all done

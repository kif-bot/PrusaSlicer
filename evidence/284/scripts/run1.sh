#!/bin/bash
# #284 first pass: generated models on 3.0 (master 3eb457e631, our build tree) and 2.9.7 (the E33 2.9.7 build, read
# only), one run at a time inside this job's memory cgroup (--memory 20g), each with a timeout and an address-space
# cap (bounded.py), RSS sampled every second, 3.0 with the debug log to place the seam placer init.
set -u
cd "$(dirname "$0")/.."
L=${BUILD:-build}/src/slic3r-app-launcher/slic3r-app-launcher
P=${PS297:-prusa-slicer-2.9.7}
O=e284/run1; rm -rf $O; mkdir -p $O/l
export HOME=$PWD/$O/home; mkdir -p $HOME
M=e284/models
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
INI=  # no 2.9.7 vendor profile in this pass; the 2.9.7 runs are in run3 and run5
DD=$PWD/$O/datadir297; mkdir -p $DD/vendor
[ -n "$INI" ] && cp "$INI" $DD/vendor/PrusaResearch.ini
printf '[vendor:PrusaResearch]\nMK3S = 0.4\n' > $DD/PrusaSlicer.ini
P297=(--datadir "$DD" --printer-profile "Original Prusa i3 MK3S & MK3S+" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA" --bed-shape 0x0,400x0,400x400,0x400 --center 200,200)
echo "ini: $INI" > $O/runs.txt
r30() { local n=$1; shift
  BOUNDED_SAMPLE=$O/l/$n.rss python3 -B e284/scripts/bounded.py "$n" 900 24 $O/l/$n.log -- $L "${MK3S[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode -g -o $O/$n.gcode "$@" >> $O/runs.jsonl
  rm -f $O/$n.gcode; }
r297() { local n=$1; shift
  BOUNDED_SAMPLE=$O/l/$n.rss python3 -B e284/scripts/bounded.py "$n" 900 24 $O/l/$n.log -- $P "${P297[@]}" --arc-fitting disabled --skirts 0 --no-binary-gcode --export-gcode -o $O/$n.gcode "$@" >> $O/runs.jsonl
  rm -f $O/$n.gcode; }
C=(--center 125,105)
for s in 6 12 24; do r30 30-bin_s$s "${C[@]}" $M/bin_s$s.stl; done
for h in 10 40; do r30 30-bin_s24_h$h "${C[@]}" $M/bin_s24_h$h.stl; done
r30 30-cell_s24_x25 --duplicate 25 $M/cell_s24.stl
for k in 16 128; do r30 30-holes_$k "${C[@]}" $M/holes_$k.stl; done
r30 30-bin_s24_p6 "${C[@]}" --perimeters 6 $M/bin_s24.stl
for sp in rear random nearest; do r30 30-bin_s24_$sp "${C[@]}" --seam-position $sp $M/bin_s24.stl; done
if [ -n "$INI" ]; then
  for s in 6 12 24; do r297 297-bin_s$s $M/bin_s$s.stl; done
  r297 297-bin_s24_h40 $M/bin_s24_h40.stl
  r297 297-holes_128 $M/holes_128.stl
  r297 297-bin_s24_nearest --seam-position nearest $M/bin_s24.stl
fi
echo "all done" >> $O/runs.txt

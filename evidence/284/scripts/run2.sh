#!/bin/bash
# #284 second pass: a temporary instrumented build (RSS, malloc in-use and element counts after each step of the seam
# placer init; patch reverted right after the build), and the 2.9.7 curve with the 2.9.7 vendor profile.
set -u
cd "$(dirname "$0")/.."
B=${BUILD:-build}; D=$B/src/slic3r-app-launcher
O=e284/run2; rm -rf $O; mkdir -p $O/l
S() { echo "$*" | tee -a $O/runs.txt; }
md5sum -c --quiet tree.md5 > $O/md5-start.txt 2>&1; S "tree is the tested tree: rc=$?"
git apply e284/seam-instrumentation.patch > $O/apply.txt 2>&1; rc=$?; S "patch rc=$rc"
if [ $rc -eq 0 ]; then
  cmake --build $B -j8 --target slic3r-app-launcher > $O/build.log 2>&1; S "instrumented build rc=$?"
  cp $D/slic3r-app-launcher $D/slic3r-app-launcher.i284
  git apply -R e284/seam-instrumentation.patch; S "patch reverted rc=$?"
  md5sum -c --quiet tree.md5 > $O/md5-end.txt 2>&1; S "tree is the tested tree again: rc=$?"
  cmake --build $B -j8 --target slic3r-app-launcher > $O/build-restore.log 2>&1; S "restore build rc=$?"
fi
export HOME=$PWD/$O/home; mkdir -p $HOME
M=e284/models
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
DD=$PWD/$O/datadir297; mkdir -p $DD/vendor; cp e284/ini297/PrusaResearch.ini $DD/vendor/
printf '[vendor:PrusaResearch]\nMK3S = 0.4\n' > $DD/PrusaSlicer.ini
P297=(--datadir "$DD" --printer-profile "Original Prusa i3 MK3S & MK3S+" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA" --bed-shape 0x0,400x0,400x400,0x400 --center 200,200)
ri() { local n=$1; shift
  BOUNDED_SAMPLE=$O/l/$n.rss python3 -B e284/scripts/bounded.py "$n" 900 24 $O/l/$n.log -- $D/slic3r-app-launcher.i284 "${MK3S[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode -g -o $O/$n.gcode "$@" >> $O/runs.jsonl
  rm -f $O/$n.gcode; }
r297() { local n=$1; shift
  BOUNDED_SAMPLE=$O/l/$n.rss python3 -B e284/scripts/bounded.py "$n" 900 24 $O/l/$n.log -- ${PS297:-prusa-slicer-2.9.7} "${P297[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode --export-gcode -o $O/$n.gcode "$@" >> $O/runs.jsonl
  rm -f $O/$n.gcode; }
C=(--center 125,105)
if [ -x $D/slic3r-app-launcher.i284 ]; then
  ri i-bin_s24 "${C[@]}" $M/bin_s24.stl
  ri i-bin_s24_h40 "${C[@]}" $M/bin_s24_h40.stl
  ri i-bin_s24_nearest "${C[@]}" --seam-position nearest $M/bin_s24.stl
  ri i-cell_s24_x25 --duplicate 25 $M/cell_s24.stl
  ri i-holes_16 "${C[@]}" $M/holes_16.stl
fi
for s in 6 12 24; do r297 297-bin_s$s $M/bin_s$s.stl; done
for h in 10 40; do r297 297-bin_s24_h$h $M/bin_s24_h$h.stl; done
r297 297-bin_s24_nearest --seam-position nearest $M/bin_s24.stl
r297 297-holes_16 $M/holes_16.stl
S "all done"

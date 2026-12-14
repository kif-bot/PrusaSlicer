#!/bin/bash
# #284 fifth pass: the thread names of 3.0 and 2.9.7 (which pools add the threads, and so the malloc arenas), on one
# small and one large model, plus the 60 mm bin on 3.0 with the arena count capped at the 2.9.7 level of threads.
set -u
cd "$(dirname "$0")/.."
L=${BUILD:-build}/src/slic3r-app-launcher/slic3r-app-launcher
P=${PS297:-prusa-slicer-2.9.7}
O=e284/run5; rm -rf $O; mkdir -p $O/l $O/m
S() { echo "$*" | tee -a $O/runs.txt; }
export HOME=$PWD/$O/home; mkdir -p $HOME
M=e284/models
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
DD=$PWD/$O/datadir297; mkdir -p $DD/vendor; cp e284/ini297/PrusaResearch.ini $DD/vendor/
printf '[vendor:PrusaResearch]\nmodel:MK3S = 0.4\n\n[filaments]\nGeneric PLA = 1\n' > $DD/PrusaSlicer.ini
P297=(--datadir "$DD" --printer-profile "Original Prusa i3 MK3S & MK3S+" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA")
python3 -B e284/scripts/bounded.py cfg297 120 24 $O/l/cfg297.log -- $P "${P297[@]}" --save $O/cfg297.ini > /dev/null
grep -q '^printer_settings_id = Original Prusa i3 MK3S & MK3S+$' $O/cfg297.ini || { S "2.9.7 MK3S profile did not load"; S "all done"; exit 2; }
hdr() { grep -a -E '^; (printer_settings_id|bed_shape) = ' "$1" | sed "s/^/$2 /" >> $O/headers.txt; }
r() { local n=$1 as=$2; shift 2
  BOUNDED_SAMPLE=$O/l/$n.rss python3 -B e284/scripts/bounded.py "$n" 900 $as $O/l/$n.log -- "$@" >> $O/runs.jsonl
  [ -f $O/$n.gcode ] && hdr $O/$n.gcode $n; rm -f $O/$n.gcode; }
s30() { local n=$1 as=$2 pre=$3; shift 3
  r $n $as env $pre python3 -B e284/scripts/mapsnap.py $O/m/$n -- $L "${MK3S[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode -g -o $O/$n.gcode "$@"; }
s297() { local n=$1 as=$2 pre=$3; shift 3
  r $n $as env $pre python3 -B e284/scripts/mapsnap.py $O/m/$n -- $P "${P297[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode --export-gcode -o $O/$n.gcode "$@"; }
s30 30-cell_x25 24 X=1 --duplicate 25 $M/cell_s24.stl
s297 297-cell_x25 24 X=1 --duplicate 25 $M/cell_s24.stl
s30 30-bin_s24 24 X=1 --center 125,105 $M/bin_s24.stl
s30 30-bin_s24_h60_arena32 24 MALLOC_ARENA_MAX=32 --center 125,105 $M/bin_s24_h60.stl
s30 30-bin_s24_h60_nogl 24 "X=1 LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=0" --center 125,105 $M/bin_s24_h60.stl
S "all done"

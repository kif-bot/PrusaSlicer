#!/bin/bash
# #284 third pass: address space (VmSize) as well as RSS. 2.9.7 with the fixed profile setup (#943: the "model:"
# prefix, stop when MK3S does not load, printer and bed checked in every G-code). Map snapshots and malloc arena /
# thread count diagnostics on 3.0. The 60 mm bin under the same 24 GB address-space limit on 3.0 and 2.9.7.
set -u
cd "$(dirname "$0")/.."
L=${BUILD:-build}/src/slic3r-app-launcher/slic3r-app-launcher
P=${PS297:-prusa-slicer-2.9.7}
O=e284/run3; rm -rf $O; mkdir -p $O/l $O/m
S() { echo "$*" | tee -a $O/runs.txt; }
export HOME=$PWD/$O/home; mkdir -p $HOME
S "nproc $(nproc); $(grep Cpus_allowed_list /proc/self/status); cgroup memory.max $(cat /sys/fs/cgroup/memory.max 2>/dev/null)"
M=e284/models
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
DD=$PWD/$O/datadir297; mkdir -p $DD/vendor; cp e284/ini297/PrusaResearch.ini $DD/vendor/
printf '[vendor:PrusaResearch]\nmodel:MK3S = 0.4\n\n[filaments]\nGeneric PLA = 1\n' > $DD/PrusaSlicer.ini
P297=(--datadir "$DD" --printer-profile "Original Prusa i3 MK3S & MK3S+" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA")
python3 -B e284/scripts/bounded.py cfg297 120 24 $O/l/cfg297.log -- $P "${P297[@]}" --save $O/cfg297.ini > /dev/null
grep -q '^printer_settings_id = Original Prusa i3 MK3S & MK3S+$' $O/cfg297.ini || { S "2.9.7 MK3S profile did not load"; S "all done"; exit 2; }
S "2.9.7 MK3S profile loaded"
hdr() { grep -a -E '^; (printer_settings_id|bed_shape|print_settings_id|filament_settings_id) = ' "$1" | sed "s/^/$2 /" >> $O/headers.txt; }
# bounded.py <label> <timeout> <as_gb>: RLIMIT_AS = as_gb, RSS and VmSize sampled every second.
r30() { local n=$1 as=$2; shift 2
  BOUNDED_SAMPLE=$O/l/$n.rss python3 -B e284/scripts/bounded.py "$n" 900 $as $O/l/$n.log -- "$@" >> $O/runs.jsonl
  [ -f $O/$n.gcode ] && hdr $O/$n.gcode $n; rm -f $O/$n.gcode; }
s30() { local n=$1 as=$2 pre=$3; shift 3
  r30 $n $as env $pre python3 -B e284/scripts/mapsnap.py $O/m/$n -- $L "${MK3S[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode -g -o $O/$n.gcode "$@"; }
s297() { local n=$1 as=$2 pre=$3; shift 3
  r30 $n $as env $pre python3 -B e284/scripts/mapsnap.py $O/m/$n -- $P "${P297[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode --export-gcode -o $O/$n.gcode "$@"; }
B4=(--bed-shape 0x0,400x0,400x400,0x400 --center 200,200)
# The same bed on both (the bins are 209.5 mm wide; the MK3S bed is 210 mm deep).
s30 30-bin_s24 24 X=1 "${B4[@]}" $M/bin_s24.stl
s297 297-bin_s24 24 X=1 "${B4[@]}" $M/bin_s24.stl
s30 30-cell_x25 24 X=1 --duplicate 25 $M/cell_s24.stl
s297 297-cell_x25 24 X=1 --duplicate 25 $M/cell_s24.stl
s30 30-bin_s24_arena1 24 MALLOC_ARENA_MAX=1 "${B4[@]}" $M/bin_s24.stl
s30 30-bin_s24_arena2 24 MALLOC_ARENA_MAX=2 "${B4[@]}" $M/bin_s24.stl
s30 30-bin_s24_cpu4 24 "X=1 taskset -c 0-3" "${B4[@]}" $M/bin_s24.stl
# reproducer: the 60 mm bin under the same 24 GB address-space limit
s30 30-bin_s24_h60 24 X=1 "${B4[@]}" $M/bin_s24_h60.stl
s297 297-bin_s24_h60 24 X=1 "${B4[@]}" $M/bin_s24_h60.stl
s30 30-bin_s24_h60_arena2 24 MALLOC_ARENA_MAX=2 "${B4[@]}" $M/bin_s24_h60.stl
# 2.9.7 curve again with the profile that loads
for s in 6 12; do s297 297-bin_s$s 24 X=1 "${B4[@]}" $M/bin_s$s.stl; s30 30-bin_s$s 24 X=1 "${B4[@]}" $M/bin_s$s.stl; done
for h in 10 40; do s297 297-bin_s24_h$h 24 X=1 "${B4[@]}" $M/bin_s24_h$h.stl; s30 30-bin_s24_h$h 24 X=1 "${B4[@]}" $M/bin_s24_h$h.stl; done
s297 297-holes_16 24 X=1 "${B4[@]}" $M/holes_16.stl
s30 30-holes_16 24 X=1 "${B4[@]}" $M/holes_16.stl
S "all done"

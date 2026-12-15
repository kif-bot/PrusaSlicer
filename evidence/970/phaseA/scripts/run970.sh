#!/bin/bash
# #970 Phase A: where "Bridge over infill" spends its time on plates with many round holes, and how it scales.
# Runs inside the build environment from the root of the source tree (master + scripts/boi970-timers.patch, the
# temporary timers). BUILD is the build tree, PS297 the 2.9.7 binary (optional).
# Output: e970/out/<run>.lines (the timer lines and the step lines of the log, nothing else), e970/out/runs.tsv.
set -u
export LC_ALL=C
cd "$(dirname "$0")/.."
BUILD=${BUILD:-build}
L=$BUILD/src/slic3r-app-launcher/slic3r-app-launcher
O=${OUT:-e970/out}; mkdir -p $O e970/log  # kept on purpose: a rerun resumes
M=e970/models
export HOME=$PWD/e970/home; rm -rf "$HOME"; mkdir -p "$HOME"
S() { echo "$*" | tee -a $O/runs.txt; }

S "binary has timers: $(grep -a -c 'BOI970 total' $L || true)"
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
[ -f $O/runs.tsv ] || printf 'run\tversion\texit\tseconds\tprinter_settings_id\tbed_shape\n' > $O/runs.tsv

hdr() { local id bed
  id=$(grep -a -m1 '^; printer_settings_id = ' "$1" | sed 's/^; printer_settings_id = //')
  bed=$(grep -a -m1 '^; bed_shape = ' "$1" | sed 's/^; bed_shape = //')
  printf '%s\t%s' "${id:-?}" "${bed:-?}"; }

# run <name> <version> <timeout s> <command...>
run() { local n=$1 ver=$2 to=$3; shift 3
  local t0 t1 rc
  # Resume: skip a run that finished before (any exit but a kill, 137).
  if awk -F'\t' -v n="$n" '$1 == n && $3 != 137 {f=1} END {exit !f}' $O/runs.tsv; then S "$n skipped (done before)"; return; fi
  sed -i "/^$n\t/d" $O/runs.tsv
  t0=$(date +%s.%N)
  timeout -k 30 "$to" "$@" > e970/log/$n.log 2>&1; rc=$?
  t1=$(date +%s.%N)
  grep -a -E 'Bridge over infill|BOI970|Slicing process finished|Exporting G-code|bad_alloc' e970/log/$n.log \
    | sed -E 's/^\[[0-9-]+ ([0-9:.]+)\] /[\1] /' > $O/$n.lines
  printf '%s\t%s\t%s\t%.1f\t%s\n' "$n" "$ver" "$rc" "$(awk -v a="$t0" -v b="$t1" 'BEGIN{print b-a}')" "$(hdr $O/$n.gcode 2>/dev/null)" >> $O/runs.tsv
  rm -f $O/$n.gcode
  S "$n $ver exit=$rc"; }

r30() { local n=$1 to=$2; shift 2
  run "30-$n" 3.0 "$to" $L "${MK3S[@]}" --arc-fitting disabled --skirts 0 --loglevel 3 --no-binary-gcode \
    -g -o $O/30-$n.gcode --center 125,105 "$@" $M/$n.stl; }

# 3.0: vertex count per hole, then hole count, then the plate of the issue; the slow ones last.
for k in 16 32 64; do r30 seg_$k 900; done
for c in 12 24; do r30 cnt_$c 900; done
r30 seg_128 1500
r30 holes_128 1500
# The byte-exact holes_128 of evidence/284 (gen284.py, sha256 85921f69...), when staged.
[ -f $M/holes_128_284.stl ] && r30 holes_128_284 1500
# The evidence/284 run1 command exactly (debug log level; there 457 s), on its own model when staged.
H284=$M/holes_128_284.stl; [ -f $H284 ] || H284=$M/holes_128.stl
run 30-holes_128_ll4 3.0 1500 $L "${MK3S[@]}" --arc-fitting disabled --skirts 0 --loglevel 4 --no-binary-gcode \
  -g -o $O/30-holes_128_ll4.gcode --center 125,105 $H284
r30 cnt_48 2400
r30 seg_256 2400

# Optional sampling profile of seg_128 (function names only).
if command -v perf > /dev/null && perf record -o /dev/null -- true > /dev/null 2>&1; then
  timeout -k 30 1500 perf record -F 199 -g -o e970/log/perf.data -- $L "${MK3S[@]}" --arc-fitting disabled --skirts 0 \
    --loglevel 1 --no-binary-gcode -g -o $O/perf.gcode --center 125,105 $M/seg_128.stl > /dev/null 2>&1
  perf report -i e970/log/perf.data --stdio --no-children --sort symbol --percent-limit 0.5 2> /dev/null \
    | grep -v '^#' | grep -v '^$' | head -120 > $O/perf-seg_128.txt
  rm -f $O/perf.gcode
  S "perf: done"
else
  S "perf: not available"
fi

# 2.9.7 on the same models (same profile names in the 2.9.7 bundle; the header is checked per run).
P=${PS297:-}
if [ -n "$P" ] && [ -x "$P" ]; then
  DD=$PWD/e970/datadir297; rm -rf "$DD"; mkdir -p "$DD/vendor"; cp e970/ini297/PrusaResearch.ini "$DD/vendor/"
  printf '[vendor:PrusaResearch]\nmodel:MK3S = 0.4\n\n[filaments]\nGeneric PLA = 1\n' > "$DD/PrusaSlicer.ini"
  P297=(--datadir "$DD" --printer-profile "Original Prusa i3 MK3S & MK3S+" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA")
  r297() { local n=$1 to=$2
    run "297-$n" 2.9.7 "$to" "$P" "${P297[@]}" --arc-fitting disabled --skirts 0 --loglevel 3 --no-binary-gcode \
      --export-gcode -o $O/297-$n.gcode --center 125,105 $M/$n.stl; }
  for k in 16 32 64 128; do r297 seg_$k 1500; done
  for c in 12 24; do r297 cnt_$c 900; done
  r297 holes_128 1500
  [ -f $M/holes_128_284.stl ] && r297 holes_128_284 1500
else
  S "2.9.7: binary not found"
fi
S "all done"

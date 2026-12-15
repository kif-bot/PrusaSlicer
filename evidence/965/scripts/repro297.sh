#!/bin/bash
# The #965 cases on PrusaSlicer 2.9.7 with its bundled Prusa profiles.
# Usage: repro297.sh <prusa-slicer 2.9.7> <2.9.7 PrusaResearch.ini> <out dir>; run from the directory holding cube.stl.
set -u
P="$1"; INI="$2"; OUT="$3"; mkdir -p "$OUT"; HERE=$(cd "$(dirname "$0")" && pwd); DD=$PWD/$OUT/datadir; mkdir -p "$DD/vendor"
cp "$INI" "$DD/vendor/PrusaResearch.ini"
# The "model:" prefix installs the printer models; without it 2.9.7 silently uses "- default FFF -".
printf '[vendor:PrusaResearch]\nmodel:MK3S = 0.4\nmodel:MK4S = 0.4\n\n[filaments]\nGeneric PLA = 1\nGeneric PLA @MK4S = 1\n' > "$DD/PrusaSlicer.ini"
MK3S=(--datadir "$DD" --printer-profile "Original Prusa i3 MK3S & MK3S+" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA")
MK4S=(--datadir "$DD" --printer-profile "Original Prusa MK4S 0.4 nozzle" --print-profile "0.20mm STRUCTURAL @MK4S 0.4" --material-profile "Generic PLA @MK4S")
"$P" "${MK3S[@]}" --save "$OUT/cfg_mk3s.ini" > "$OUT/cfg_mk3s.log" 2>&1
"$P" "${MK4S[@]}" --save "$OUT/cfg_mk4s.ini" > "$OUT/cfg_mk4s.log" 2>&1
grep -E '^(printer_settings_id|binary_gcode|output_filename_format) =' "$OUT/cfg_mk3s.ini" "$OUT/cfg_mk4s.ini" | sed "s|^$OUT/||" > "$OUT/profiles.txt"
run() {
  local n="$1" o="$2"; shift 2
  local d="$OUT/$n"; mkdir -p "$d"
  local target="$d/$o"; [ "$o" = dir ] && target="$d/"
  "$P" "$@" --export-gcode -o "$target" > "$OUT/$n.out" 2> "$OUT/$n.err"
  local rc=$?  # read before any command substitution resets $?
  python3 -B "$HERE/report.py" "$n" "$rc" "$d" "$OUT/$n.err" >> "$OUT/runs.jsonl"
}
: > "$OUT/runs.jsonl"
run a          a.gcode     "${MK3S[@]}" --no-binary-gcode --output-filename-format job.bgcode cube.stl
run a_dir      dir         "${MK3S[@]}" --no-binary-gcode --output-filename-format job.bgcode cube.stl
mkdir -p "$OUT/project"
"$P" "${MK3S[@]}" --no-binary-gcode --output-filename-format '{input_filename_base}.bgcode' --export-3mf -o "$OUT/project/cube.3mf" cube.stl > "$OUT/project.out" 2>&1
run b1         dir         --datadir "$DD" "$OUT/project/cube.3mf"
run b2         dir         --datadir "$DD" --no-binary-gcode "$OUT/project/cube.3mf"
run c          dir         "${MK3S[@]}" --binary-gcode --output-filename-format job.gcode cube.stl
run q2         x.bgcode    "${MK3S[@]}" --no-binary-gcode --output-filename-format job.gcode cube.stl
run q2_upper   x.BGCODE    "${MK3S[@]}" cube.stl
run on_o_bg    x.bgcode    "${MK3S[@]}" --binary-gcode --output-filename-format job.gcode cube.stl
run on_o_g     x.gcode     "${MK3S[@]}" --binary-gcode --output-filename-format job.bgcode cube.stl
run mk3s_stock dir         "${MK3S[@]}" cube.stl
run mk4s_stock dir         "${MK4S[@]}" cube.stl
echo "==> repro297 done"

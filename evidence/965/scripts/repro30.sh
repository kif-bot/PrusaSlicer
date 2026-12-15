#!/bin/bash
# #965 cases on the 3.0 CLI. Usage: repro30.sh <CLI> <out dir>; run from the directory holding cube.stl.
# Each case runs in its own empty directory <out>/<case>/; a "dir" output is that directory.
set -u
CLI="$1"; OUT="$2"; mkdir -p "$OUT"; HERE=$(cd "$(dirname "$0")" && pwd)
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
"$CLI" --query-print-tool-filament-profiles --printer-profile "Prusa MK4S 0.4 HF" > "$OUT/mk4s_query.json" 2> "$OUT/mk4s_query.err"
# The profiles below are among those the query lists for this printer.
MK4S=(--printer-profile "Prusa MK4S 0.4 HF" --print-profile "0.20mm STRUCTURAL @MK4S 0.4HF" --material-profile "Generic PLA@MK4S HF0.4@MK4S 0.4")
run() {  # <case> <output: name or "dir"> <args...>
  local n="$1" o="$2"; shift 2
  local d="$OUT/$n"; mkdir -p "$d"
  local target="$d/$o"; [ "$o" = dir ] && target="$d/"
  "$CLI" "$@" -g -o "$target" > "$OUT/$n.out" 2> "$OUT/$n.err"
  local rc=$?  # read before any command substitution resets $?
  python3 -B "$HERE/report.py" "$n" "$rc" "$d" "$OUT/$n.err" >> "$OUT/runs.jsonl"
}
: > "$OUT/runs.jsonl"
run a          a.gcode     "${MK3S[@]}" --no-binary-gcode --output-filename-format job.bgcode cube.stl
run a_dir      dir         "${MK3S[@]}" --no-binary-gcode --output-filename-format job.bgcode cube.stl
# b1/b2: a project saved with binary_gcode off and the name format {input_filename_base}.bgcode
mkdir -p "$OUT/project"
"$CLI" "${MK3S[@]}" --no-binary-gcode --output-filename-format '{input_filename_base}.bgcode' --export-3mf -o "$OUT/project/cube.3mf" cube.stl > "$OUT/project.out" 2>&1
run b1         dir         "$OUT/project/cube.3mf"
run b2         dir         --no-binary-gcode "$OUT/project/cube.3mf"
run c          dir         "${MK3S[@]}" --binary-gcode --output-filename-format job.gcode cube.stl
run q2         x.bgcode    "${MK3S[@]}" --no-binary-gcode --output-filename-format job.gcode cube.stl
run q2_upper   x.BGCODE    "${MK3S[@]}" cube.stl
run on_o_bg    x.bgcode    "${MK3S[@]}" --binary-gcode --output-filename-format job.gcode cube.stl
run on_o_g     x.gcode     "${MK3S[@]}" --binary-gcode --output-filename-format job.bgcode cube.stl
run mk3s_stock dir         "${MK3S[@]}" cube.stl
run mk4s_stock dir         "${MK4S[@]}" cube.stl
echo "==> repro30 done"

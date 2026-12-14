#!/bin/bash
# Side finding of the #278 corpus: --no-binary-gcode is not honoured. The 3.0 CLI takes the G-code
# format from the extension of output_filename_format, not from binary_gcode.
# Usage: bin285.sh <3.0 launcher> <out dir> [2.9.7 binary]; run from e33/. Generated cube only.
L="$1"; O="$2"; L297="${3:-}"
mkdir -p "$O/home"; export HOME=$PWD/$O/home
python3 -B - "$O/cube.stl" <<'PY'
import sys
s = 20.0
v = [(x, y, z) for x in (0, s) for y in (0, s) for z in (0, s)]
f = [(0,2,3),(0,3,1),(4,5,7),(4,7,6),(0,1,5),(0,5,4),(2,6,7),(2,7,3),(0,4,6),(0,6,2),(1,3,7),(1,7,5)]
with open(sys.argv[1], "w") as o:
    o.write("solid cube\n")
    for a, b, c in f:
        o.write(" facet normal 0 0 0\n  outer loop\n")
        for i in (a, b, c):
            o.write("   vertex %g %g %g\n" % v[i])
        o.write("  endloop\n endfacet\n")
    o.write("endsolid cube\n")
PY
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
fmt() { # fmt <file>: binary or ascii by the first bytes
  if [ ! -s "$1" ]; then echo missing; elif [ "$(head -c 4 "$1")" = GCDE ]; then echo binary; else echo ascii; fi; }
run() { # run <case> <expected> <output> <args...>
  local c=$1 e=$2 o=$3; shift 3
  timeout 300 "$@" > "$O/$c.log" 2>&1; local rc=$?
  echo "$c: exit $rc, $(basename "$o") is $(fmt "$o"), expected $e" | tee -a "$O/summary.txt"; }
: > "$O/summary.txt"
# 1. A name format ending in .bgcode with binary G-code off: ASCII expected (as the desktop app and 2.9.7).
run a-format-bgcode-binary-off ascii "$O/a.gcode" "$L" "${MK3S[@]}" --no-binary-gcode --output-filename-format "job.bgcode" -g -o "$O/a.gcode" "$O/cube.stl"
# 2. A generated project storing that pair (binary_gcode = false, a .bgcode name format), sliced as it is
#    and with --no-binary-gcode.
run b0-export-project - "$O/proj.3mf" "$L" "${MK3S[@]}" --no-binary-gcode --output-filename-format "{input_filename_base}.bgcode" --export-3mf -o "$O/proj.3mf" "$O/cube.stl"
unzip -p "$O/proj.3mf" 'Metadata/*' 2>/dev/null | grep -a -o -E '"?(binary_gcode|output_filename_format)"?[ :=]+[^,;}]*' | sort -u > "$O/proj-config.txt"
run b1-project-as-is ascii "$O/b1.gcode" "$L" -g -o "$O/b1.gcode" "$O/proj.3mf"
run b2-project-no-binary ascii "$O/b2.gcode" "$L" --no-binary-gcode -g -o "$O/b2.gcode" "$O/proj.3mf"
# 3. The other way round: binary G-code on, a .gcode name format.
run c-format-gcode-binary-on "binary (desktop app default)" "$O/c.gcode" "$L" "${MK3S[@]}" --binary-gcode --output-filename-format "job.gcode" -g -o "$O/c.gcode" "$O/cube.stl"
# 4. 2.9.7 with case 1 (default configuration, binary G-code off).
if [ -n "$L297" ]; then
  run d-297-format-bgcode-binary-off ascii "$O/d.gcode" "$L297" --no-binary-gcode --output-filename-format "job.bgcode" --export-gcode -o "$O/d.gcode" "$O/cube.stl"
fi
rm -f "$O"/*.gcode
echo "==> bin285 done"

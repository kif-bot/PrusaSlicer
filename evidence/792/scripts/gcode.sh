#!/bin/bash
# gcode.sh <slicer> <out dir>: slices the #792 variants with the command line of <slicer>, text
# G-code, then sums the extrusion per object and tool (tools.py).
SLICER=$1; OUT=$2; HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
export HOME=$OUT/profile; mkdir -p "$HOME"
: > "$OUT/exit.txt"
for v in i792-object i792-part i792-off i792-modifier; do
    (cd "$HERE/../in" && "$SLICER" --export-gcode -o "$OUT/$v.gcode" "$v.3mf") > "$OUT/$v.log" 2>&1
    echo "$v exit=$?" >> "$OUT/exit.txt"
done
cat "$OUT/exit.txt"
python3 "$HERE/tools.py" "$OUT"/*.gcode > "$OUT/tools.txt"; cat "$OUT/tools.txt"
echo '==> Done.'

#!/bin/bash
# gcode.sh <build dir> <out dir>: slices the #195 project (object 1 with "Wipe into this object")
# and a control without the option, text G-code.
BUILD=$1; OUT=$2; HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
export HOME=$OUT/profile; mkdir -p "$HOME"
for v in i195-wipe i195-nowipe i195-notower-t3; do
    (cd "$HERE/in" && "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --export-gcode -o "$OUT/$v.gcode" "$v.3mf") > "$OUT/$v.log" 2>&1
    echo "$v exit=$?" >> "$OUT/exit.txt"
done
cat "$OUT/exit.txt"
echo '==> Done.'

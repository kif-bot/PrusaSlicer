#!/bin/sh
# Usage: check_all.sh SIDE   (SIDE = before | after): the G-code order check (V4) of every case.
cd "$(dirname "$0")"
S=$1
for f in "$S"/project_bed1.gcode "$S"-arrange/one-bed/*.gcode "$S"-arrange/all/*.gcode "$S"-boxes/placed/*.gcode "$S"-boxes/arranged/*.gcode; do
  [ -f "$f" ] || continue
  echo "== $f"
  python3 -I check_gcode_order.py "$f" geometries.json COREONE
done

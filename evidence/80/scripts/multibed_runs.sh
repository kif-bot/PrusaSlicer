#!/bin/bash
# Usage: multibed_runs.sh <launcher> <project dir> <outdir>: exports the G-code of each bed of the two-bed
# projects (one without and one with a stored preview) and lists their thumbnail blocks.
set -u
L=$(readlink -f "$1"); P=$(readlink -f "$2"); O=$(readlink -m "$3"); rm -rf "$O"; mkdir -p "$O/data"
for p in two_beds two_beds_with_preview; do
  mkdir -p "$O/$p"
  dbus-run-session -- "$L" --export-gcode --datadir "$O/data" --thumbnails=16x16/QOI,313x173/PNG,440x240/PNG --binary-gcode=0 -o "$O/$p" "$P/$p.3mf" > "$O/$p.log" 2>&1
  echo "$p exit=$?"
  for g in "$O/$p"/*.gcode; do echo "  $(basename "$g"): $(grep -cE '^; thumbnail(_QOI|_JPG)? begin' "$g") thumbnail blocks"; done
done

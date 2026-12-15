#!/bin/bash
# Slice every case of cases.txt with PrusaSlicer 2.9.7 (public tag) and its bundled Prusa profiles.
# The 3.0 profile names of cases.txt are mapped to the 2.9.7 names; the extra options are the same.
# Usage: run297.sh <prusa-slicer 2.9.7 binary> <2.9.7 resources/profiles/PrusaResearch.ini> [--arc-default]
P="$1"; INI="$2"; ARC="--arc-fitting disabled"; SUF=""
[ "$3" = "--arc-default" ] && { ARC=""; SUF="_arcdef"; }
DD=$PWD/datadir297
mkdir -p "$DD/vendor" out297
cp "$INI" "$DD/vendor/PrusaResearch.ini"
printf '[vendor:PrusaResearch]\nmodel:MK3S = 0.4\nmodel:MINI = 0.4\n' > "$DD/PrusaSlicer.ini"
grep -v '^#' scripts/cases.txt | grep -v '^\s*$' | while IFS='|' read -r name model print fil extra; do
  printer="Original Prusa i3 MK3S & MK3S+"
  case "$print" in *MINI*) printer="Original Prusa MINI & MINI+";; esac
  print297="${print% 0.4}"
  fil297="${fil%%@*}"; fil297="${fil297% }"
  extra="${extra/N08/--nozzle-diameter 0.8}"
  [ -n "$ONLY" ] && [[ "$name" != $ONLY* ]] && continue
  for gen in arachne classic; do
    o=out297/${name}_${gen}${SUF}.gcode
    # shellcheck disable=SC2086
    $P --datadir "$DD" --printer-profile "$printer" --print-profile "$print297" --material-profile "$fil297" \
       --perimeter-generator $gen $ARC --skirts 0 $extra --center 125,105 --no-binary-gcode \
       --export-gcode -o "$o" "models/$model.stl" > "$o.log" 2>&1 || echo "FAILED $o"
  done
done
echo "==> run297 done"

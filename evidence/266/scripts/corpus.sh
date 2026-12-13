#!/bin/bash
# Corpus master vs head for #266: slice every case with both CLI binaries and keep the G-code.
# Usage: corpus.sh <launcher-master> <launcher-head> <out-dir>; run from the root of the source tree.
set -u
LM=$1; LH=$2; OUT=$3
mkdir -p "$OUT"
CORE=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4")
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
TD=tests/data
RAMP=(--travel-ramping-lift --travel-max-lift 1.5 --travel-slope 3)
NORAMP=(--no-travel-ramping-lift)
TEMPS=(--first-layer-temperature 230 --temperature 215 --first-layer-bed-temperature 70 --bed-temperature 60)
G92=$';BETWEEN_OBJECTS\nG92 E0'
PARK='G1 X5 Y5 F6000 ; E266_PARK'
PARKZ=$'G1 Z1 F600 ; E266_DOWN\nG1 X5 Y5 F6000 ; E266_PARK'
JOBS=$OUT/jobs.txt; : > "$JOBS"
add() { printf '%q ' "$@" >> "$JOBS"; echo >> "$JOBS"; }
for m in A cube_with_hole frog_legs; do
  add "seq-$m-empty-ramp-firmware" "${CORE[@]}" --complete-objects --duplicate 3 "${RAMP[@]}" --gcode-label-objects firmware $TD/$m.obj
  add "seq-$m-empty-noramp-octoprint" "${CORE[@]}" --complete-objects --duplicate 3 "${NORAMP[@]}" --gcode-label-objects octoprint $TD/$m.obj
  add "seq-$m-g92-ramp-firmware" "${CORE[@]}" --complete-objects --duplicate 3 "${RAMP[@]}" --gcode-label-objects firmware --between-objects-gcode "$G92" $TD/$m.obj
  add "seq-$m-park-ramp-disabled" "${CORE[@]}" --complete-objects --duplicate 3 "${RAMP[@]}" --gcode-label-objects disabled --between-objects-gcode "$PARK" $TD/$m.obj
  add "seq-$m-parkz-noramp-firmware" "${CORE[@]}" --complete-objects --duplicate 3 "${NORAMP[@]}" --gcode-label-objects firmware --between-objects-gcode "$PARKZ" $TD/$m.obj
  add "seq-$m-temps-empty-ramp-firmware" "${CORE[@]}" --complete-objects --duplicate 3 "${RAMP[@]}" "${TEMPS[@]}" --gcode-label-objects firmware $TD/$m.obj
  add "seq-$m-temps-park-noramp-octoprint" "${CORE[@]}" --complete-objects --duplicate 3 "${NORAMP[@]}" "${TEMPS[@]}" --gcode-label-objects octoprint --between-objects-gcode "$PARK" $TD/$m.obj
  # Control: not sequential, the between objects G-code is not used. Must be byte-identical.
  add "sim-$m-park-ramp-firmware" "${CORE[@]}" --duplicate 3 "${RAMP[@]}" "${TEMPS[@]}" --gcode-label-objects firmware --between-objects-gcode "$PARK" $TD/$m.obj
done
add "seq-mk4-20mm_cube-g92-firmware" "${MK4[@]}" --complete-objects --duplicate 3 --gcode-label-objects firmware --between-objects-gcode "$G92" $TD/20mm_cube.obj
add "seq-mk4-20mm_cube-temps-empty-firmware" "${MK4[@]}" --complete-objects --duplicate 3 "${TEMPS[@]}" --gcode-label-objects firmware $TD/20mm_cube.obj
add "sim-mk4-20mm_cube-empty-firmware" "${MK4[@]}" --duplicate 3 "${TEMPS[@]}" --gcode-label-objects firmware $TD/20mm_cube.obj

slice() { # slice <build> <case> <args...>
  local b=$1 c=$2; shift 2
  local d=$OUT/$b; mkdir -p "$d/home-$c"
  local L=$LM; [ "$b" = head ] && L=$LH
  HOME=$d/home-$c timeout 1800 "$L" --export-gcode --binary-gcode=0 --merge "$@" --output "$d/$c.gcode" > "$d/$c.log" 2>&1
  echo "$b $c rc=$?" >> "$OUT/runs.txt"
}
: > "$OUT/runs.txt"
while read -r line; do
  eval "set -- $line"
  for b in master head; do slice $b "$@"; done
done < "$JOBS"
# The E30 test matrix with both binaries.
for b in master head; do
  L=$LM; [ $b = head ] && L=$LH
  bash "$(dirname "$0")/run_matrix.sh" "$L" e266/models "$OUT/$b-e30" > /dev/null 2>&1
done

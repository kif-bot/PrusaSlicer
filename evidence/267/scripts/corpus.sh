#!/bin/bash
# Corpus before/after: slice every case with two CLI binaries (master and the fix) and keep the G-code.
# Usage: corpus.sh <launcher-master> <launcher-head> <out-dir>
# Run from the root of the source tree (models are taken from tests/data and src/slic3r-shared/test/data),
# with e267/models holding the generated E30 boxes (gen_models.py).
set -u
LM=$1; LH=$2; OUT=$3
mkdir -p "$OUT"
CORE=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4")
TD=tests/data
JOBS=$OUT/jobs.txt; : > "$JOBS"
add() { echo "$*" >> "$JOBS"; }  # add <case> <args...> (CORE is added unless the args start with OWN)
for m in A extruder_idler frog_legs ipadstand bridge overhang cube_with_hole; do
  add "$m-ramp-firmware" --duplicate 3 --travel-ramping-lift --gcode-label-objects firmware $TD/$m.obj
  add "$m-noramp-octoprint" --duplicate 3 --no-travel-ramping-lift --gcode-label-objects octoprint $TD/$m.obj
  add "$m-ramp-nolabels" --duplicate 3 --travel-ramping-lift --gcode-label-objects disabled $TD/$m.obj
done
# spiral_vase has no command line switch: load it from a config file.
VASE=$OUT/vase.ini; echo "spiral_vase = 1" > "$VASE"
for m in pyramid 20mm_cube; do
  add "$m-vase-ramp" --load $VASE --travel-ramping-lift --gcode-label-objects firmware $TD/$m.obj
  add "$m-vase-noramp" --load $VASE --no-travel-ramping-lift --gcode-label-objects firmware $TD/$m.obj
done
# Avoid crossing perimeters: the layer change starts at the origin of the first object (review round 1 of the fix).
for m in A extruder_idler cube_with_hole; do
  add "$m-avoid-ramp-firmware" --duplicate 3 --avoid-crossing-perimeters --travel-ramping-lift --gcode-label-objects firmware $TD/$m.obj
  add "$m-avoid-noramp-firmware" --duplicate 3 --avoid-crossing-perimeters --no-travel-ramping-lift --gcode-label-objects firmware $TD/$m.obj
done
add "skirt3-avoid-ramp-firmware" --skirts 1 --skirt-height 3 --avoid-crossing-perimeters --travel-ramping-lift --gcode-label-objects firmware e267/models/cube_a.stl e267/models/cube_b.stl e267/models/cube_c.stl
add "OWN wipe_tower-mmu-avoid" --avoid-crossing-perimeters src/slic3r-shared/test/data/wipe_tower.3mf
add "seq-ramp-firmware" --complete-objects --travel-ramping-lift --gcode-label-objects firmware e267/models/seq_a.stl e267/models/seq_b.stl e267/models/seq_c.stl
add "skirt3-ramp-firmware" --skirts 1 --skirt-height 3 --travel-ramping-lift --gcode-label-objects firmware e267/models/cube_a.stl e267/models/cube_b.stl e267/models/cube_c.stl
add "OWN wipe_tower-mmu" src/slic3r-shared/test/data/wipe_tower.3mf
add "OWN wipe_tower-mmu-noramp" --no-travel-ramping-lift src/slic3r-shared/test/data/wipe_tower.3mf

slice() { # slice <build> <case> <args...>
  local b=$1 c=$2; shift 2
  local own=0; if [ "$c" = OWN ]; then own=1; c=$1; shift; fi
  local d=$OUT/$b; mkdir -p "$d/home-$c"
  local P=(); [ $own = 1 ] || P=("${CORE[@]}")
  local L=$LM; [ "$b" = head ] && L=$LH
  HOME=$d/home-$c timeout 1800 "$L" --export-gcode --binary-gcode=0 --merge "${P[@]}" "$@" --output "$d/$c.gcode" > "$d/$c.log" 2>&1
  echo "$b $c rc=$?" >> "$OUT/runs.txt"
}
: > "$OUT/runs.txt"
while read -r line; do
  eval "set -- $line"
  for b in master head; do
    slice $b "$@"
  done
done < "$JOBS"
# The E30 test matrix with both binaries.
for b in master head; do
  L=$LM; [ $b = head ] && L=$LH
  bash "$(dirname "$0")/run_matrix.sh" "$L" e267/models "$OUT/$b-e30" > /dev/null 2>&1
done

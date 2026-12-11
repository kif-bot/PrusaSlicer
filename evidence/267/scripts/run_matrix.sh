#!/bin/bash
# Slice the generated models with the PrusaSlicer 3.0 CLI over the E30 test matrix.
# Usage: run_matrix.sh <slicer-binary> <models-dir> <out-dir> [3.0|2.9]
# The binary is the CLI/launcher of the build under test, e.g. build/src/slic3r-app-launcher/slic3r-app-launcher,
# or for 2.9 a wrapper which runs the 2.9 CLI with a datadir holding the bundled PrusaResearch.ini vendor bundle.
# The profile names differ between 2.9 and 3.0; the last argument selects the set (default 3.0).
BIN=$1; M=$2; OUT=$3; VER=${4:-3.0}
mkdir -p "$OUT" "$OUT/home"
# A throwaway HOME keeps the run independent of any installed configuration.
export HOME=$OUT/home
CORE=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4")
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
if [ "$VER" = 2.9 ]; then
  CORE=(--printer-profile "Prusa CORE One HF0.4 nozzle" --print-profile "0.20mm SPEED @COREONE HF0.4" --material-profile "Prusament PLA @COREONE HF0.4")
  MK4=(--printer-profile "Original Prusa MK4 0.4 nozzle" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @PG")
fi
SIM=("$M/cube_a.stl" "$M/cube_b.stl" "$M/cube_c.stl")
SEQ=("$M/seq_a.stl" "$M/seq_b.stl" "$M/seq_c.stl")
BETWEEN='; E30_BETWEEN_OBJECTS_GCODE idx={current_object_idx}'

run() { # name, then arguments
    local name=$1; shift
    "$BIN" --export-gcode --binary-gcode=0 --merge --dont-arrange "$@" --output "$OUT/$name.gcode" > "$OUT/$name.log" 2>&1
    echo "$name exit=$?" >> "$OUT/runs.txt"
}

: > "$OUT/runs.txt"
for label in firmware octoprint; do
  for ramp in ramp noramp; do
    if [ $ramp = ramp ]; then R=(--travel-ramping-lift --travel-max-lift 1.5 --travel-slope 3); else R=(--no-travel-ramping-lift); fi
    for wipe in wipe nowipe; do
      if [ $wipe = wipe ]; then W=(--wipe); else W=(--no-wipe); fi
      run "sim_${label}_${ramp}_${wipe}" "${CORE[@]}" --gcode-label-objects $label --no-complete-objects "${R[@]}" "${W[@]}" "${SIM[@]}"
      run "seq_${label}_${ramp}_${wipe}" "${CORE[@]}" --gcode-label-objects $label --complete-objects --between-objects-gcode "$BETWEEN" "${R[@]}" "${W[@]}" "${SEQ[@]}"
    done
  done
  run "seqbrim_${label}" "${CORE[@]}" --gcode-label-objects $label --complete-objects --brim-type outer_only --brim-width 5 --between-objects-gcode "$BETWEEN" "${SEQ[@]}"
  run "simbrim_${label}" "${CORE[@]}" --gcode-label-objects $label --no-complete-objects --brim-type outer_only --brim-width 5 "${SIM[@]}"
done
# Profile defaults (no overrides except labels/sequential), CORE One and MK4S.
run "seq_coreone_profile" "${CORE[@]}" --gcode-label-objects firmware --complete-objects "${SEQ[@]}"
run "sim_coreone_profile" "${CORE[@]}" --gcode-label-objects firmware --no-complete-objects "${SIM[@]}"
run "sim_mk4_profile" "${MK4[@]}" --gcode-label-objects firmware --no-complete-objects "${SIM[@]}"
run "seq_mk4_profile" "${MK4[@]}" --gcode-label-objects firmware --complete-objects "${SEQ[@]}"
# Layer change custom G-code with a move (e.g. a timelapse park): in which block does it land?
LAYERG='G1 X10 Y200 F6000 ; E30_LAYER_GCODE_PARK'
BEFOREG='G92 E0 ; E30_BEFORE_LAYER_GCODE'
run "simlayergcode_firmware_ramp" "${CORE[@]}" --gcode-label-objects firmware --no-complete-objects --travel-ramping-lift --layer-gcode "$LAYERG" --before-layer-gcode "$BEFOREG" "${SIM[@]}"
run "simlayergcode_firmware_noramp" "${CORE[@]}" --gcode-label-objects firmware --no-complete-objects --no-travel-ramping-lift --layer-gcode "$LAYERG" --before-layer-gcode "$BEFOREG" "${SIM[@]}"
# Avoid crossing perimeters: the layer change starts at the origin of the first object (review round 1 of the fix).
for ramp in ramp noramp; do
  if [ $ramp = ramp ]; then R=(--travel-ramping-lift --travel-max-lift 1.5 --travel-slope 3); else R=(--no-travel-ramping-lift); fi
  for label in firmware octoprint; do
    run "simavoid_${label}_${ramp}" "${CORE[@]}" --gcode-label-objects $label --no-complete-objects --avoid-crossing-perimeters "${R[@]}" "${SIM[@]}"
  done
  run "seqavoid_firmware_${ramp}" "${CORE[@]}" --gcode-label-objects firmware --complete-objects --avoid-crossing-perimeters --between-objects-gcode "$BETWEEN" "${R[@]}" "${SEQ[@]}"
done

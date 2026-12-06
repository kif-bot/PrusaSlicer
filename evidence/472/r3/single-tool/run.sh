#!/bin/bash
# Slices single tool configurations without a wipe tower with the given command line launcher.
# Usage: run.sh LAUNCHER OUTDIR   (run from the directory with this script)
B=$(realpath "$1"); OUT=$(realpath -m "$2")
rm -rf "$OUT" work; mkdir -p "$OUT" work/models work/home
export HOME=$PWD/work/home
python3 gen_models.py work/models
cd work
P=(--datadir dd --loglevel 1 --printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
run() { # run NAME MODELS... -- ARGS...
  local name=$1; shift
  local models=(); while [ "$1" != "--" ]; do models+=("models/$1"); shift; done; shift
  timeout 300 "$B" "${P[@]}" "$@" --export-gcode -o "$OUT/$name.gcode" "${models[@]}" > "$OUT/$name.log" 2>&1
  echo "$name exit $?"
}
run default cube.stl --
run no-lift cube.stl -- --retract-lift 0
run lift-above cube.stl -- --retract-lift 0.6 --retract-lift-above 5
run lift-below cube.stl -- --retract-lift 0.6 --retract-lift-below 2
run ramping-vertical cube.stl -- --travel-ramping-lift --travel-max-lift 1.5 --travel-slope 0
run ramping-sloped cube.stl -- --travel-ramping-lift --travel-max-lift 1.5 --travel-slope 30
run firmware-retraction cube.stl -- --use-firmware-retraction
run no-retraction cube.stl -- --retract-length 0
run arc-fitting cube.stl -- --arc-fitting emit_center
run two-objects cube.stl small_cube.stl --
run sequential cube.stl small_cube.stl -- --complete-objects
run pyramid pyramid.stl -- --retract-before-travel 0.1
run pyramid-ramping-sloped pyramid.stl -- --retract-before-travel 0.1 --travel-ramping-lift --travel-max-lift 1.5 --travel-slope 30
# The spiral vase is not a command line option, the motion tests cover it.

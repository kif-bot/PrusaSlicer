#!/bin/bash
# Slices the comparison set. LAUNCHER = slic3r-app-launcher of the build, IN = input directory with
#   models/ (genmodels.py, gencorners.py), prep/ (prep3mf.py --mk4 copies of the prusa3d/PrusaSlicer#13559 projects),
#   15069/ (the prusa3d/PrusaSlicer#15069 attachments; *-n06.3mf made by mk06.py), OUT = output directory.
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
B5=(--brim-width 5 --brim-type outer_only)
slice() { local c=$1; shift; "$LAUNCHER" "$@" --no-binary-gcode -g --output "$OUT/$c.gcode" > "$OUT/$c.log" 2>&1; echo "$c rc=$?"; }
mkdir -p "$OUT"
slice cube-brim "${MK4[@]}" $IN/models/cube.stl "${B5[@]}" --skirts 0
slice cube-brim-skirt "${MK4[@]}" $IN/models/cube.stl "${B5[@]}" --skirts 1 --skirt-distance 2
slice cube-nobrim-skirt "${MK4[@]}" $IN/models/cube.stl --brim-width 0 --skirts 1 --skirt-distance 2
slice cube-brim-classic "${MK4[@]}" $IN/models/cube.stl "${B5[@]}" --skirts 0 --perimeter-generator classic
slice tt-inner "${MK4[@]}" $IN/models/tube_in_tube.stl --brim-width 3 --brim-type outer_and_inner --brim-separation 0.1 --skirts 0
slice tt-inner-classic "${MK4[@]}" $IN/models/tube_in_tube.stl --brim-width 3 --brim-type outer_and_inner --brim-separation 0.1 --skirts 0 --perimeter-generator classic
slice tt-inner-x2 "${MK4[@]}" $IN/models/tube_in_tube.stl --duplicate 2 --brim-width 3 --brim-type outer_and_inner --brim-separation 0.1 --skirts 0
slice cube-x3 "${MK4[@]}" $IN/models/cube.stl --duplicate 3 "${B5[@]}" --skirts 1 --skirt-distance 2
slice mush-support "${MK4[@]}" $IN/models/mush.stl "${B5[@]}" --skirts 1 --support-material everywhere
slice duplo-n3 $IN/prep/duplo-n3-mk4.3mf --dont-arrange
slice oo-n2 $IN/prep/oo-n2-mk4.3mf --dont-arrange
slice duplo-n1-classic $IN/prep/duplo-n1-mk4.3mf --dont-arrange --perimeter-generator classic
slice r347-3mf "$IN/15069/Brim shenanigans.3mf"
slice r347-n06 "$IN/15069/r347-n06.3mf"
slice r347-mk4 "${MK4[@]}" "$IN/15069/Part Studio 1.stl" "${B5[@]}" --skirts 0 --rotate-z 45
slice r347-mk4-classic "${MK4[@]}" "$IN/15069/Part Studio 1.stl" "${B5[@]}" --skirts 0 --rotate-z 45 --perimeter-generator classic
slice r347-mk4-skirt "${MK4[@]}" "$IN/15069/Part Studio 1.stl" "${B5[@]}" --skirts 1 --skirt-distance 3 --rotate-z 45
slice w347 "${MK4[@]}" $IN/models/wedge.stl "${B5[@]}" --skirts 0
for a in 20 30 45 60 90; do
  slice tri$a "${MK4[@]}" $IN/models/tri$a.stl "${B5[@]}" --skirts 0
  slice tri$a-classic "${MK4[@]}" $IN/models/tri$a.stl "${B5[@]}" --skirts 0 --perimeter-generator classic
  slice tri$a-n06 "$IN/15069/tri$a-n06.3mf"
done

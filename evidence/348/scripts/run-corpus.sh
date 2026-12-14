#!/bin/bash
# Slices the #348 corpus. usage: SLICER=<slic3r-app-launcher> IN=<inputs dir> OUT=<output dir> bash run-corpus.sh
# IN holds cube.stl, tube.stl, tube_in_tube.stl (genmodels.py) and the MK4 copies of the reporter
# projects (prep3mf.py --mk4 [--instances N]): duplo-n1-mk4.3mf, duplo-n3-mk4.3mf, oo-n1-mk4.3mf, oo-n2-mk4.3mf.
set -u
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
BR=(--brim-width 3 --brim-separation 0.1 --skirts 0)
I=$IN
mkdir -p "$OUT"
s() { local c=$1; shift; "$SLICER" "$@" --no-binary-gcode -g --output "$OUT/$c.gcode" > "$OUT/$c.log" 2>&1; echo "$c rc=$?"; }
s cube-default    "${MK4[@]}" $I/cube.stl
s cube-oi-n2      "${MK4[@]}" $I/cube.stl --duplicate 2 "${BR[@]}" --brim-type outer_and_inner
s tube-oi-n2      "${MK4[@]}" $I/tube.stl --duplicate 2 "${BR[@]}" --brim-type outer_and_inner
s tt-oi-n1        "${MK4[@]}" $I/tube_in_tube.stl --duplicate 1 "${BR[@]}" --brim-type outer_and_inner
s tt-oi-n2        "${MK4[@]}" $I/tube_in_tube.stl --duplicate 2 "${BR[@]}" --brim-type outer_and_inner
s tt-oi-n3        "${MK4[@]}" $I/tube_in_tube.stl --duplicate 3 "${BR[@]}" --brim-type outer_and_inner
s tt-io-n2        "${MK4[@]}" $I/tube_in_tube.stl --duplicate 2 "${BR[@]}" --brim-type inner_only
s tt-oo-n2        "${MK4[@]}" $I/tube_in_tube.stl --duplicate 2 "${BR[@]}" --brim-type outer_only
s tt-nobrim-n2    "${MK4[@]}" $I/tube_in_tube.stl --duplicate 2 --brim-type no_brim --skirts 0
s duplo-n1        $I/duplo-n1-mk4.3mf --dont-arrange
s duplo-n3        $I/duplo-n3-mk4.3mf --dont-arrange
s oo-n1           $I/oo-n1-mk4.3mf --dont-arrange
s oo-n2           $I/oo-n2-mk4.3mf --dont-arrange

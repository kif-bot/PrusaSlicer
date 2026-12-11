#!/usr/bin/env bash
# Confirming run for #147, from the root of a checkout of the head with a configured build in ./build.
#   EV=<this evidence directory>, BASE_LR=<LayerRegion.cpp of master d61f8241ca>,
#   FIRST_LR=<LayerRegion.cpp of the first version 200d768445>, DUCK=<the project of the issue>.
#   1. build the head: the reproducer, the guard, the related fff_print tags, ctest -j4;
#   2. slice the duck and the model set at 0 % and 15 % infill with the head;
#   3. LayerRegion.cpp of master: rebuild, reproducer (fails), guard, the same slices;
#   4. LayerRegion.cpp of 200d768445: rebuild the tests, guard (fails);
#   5. put the head LayerRegion.cpp back.
set -u
: "${EV:?}" "${BASE_LR:?}" "${FIRST_LR:?}" "${DUCK:?}"
B=build
O=out
LR=src/libslic3r/src/libslic3r/LayerRegion.cpp
mkdir -p "$O/head" "$O/master" "$O/home"
cp $LR "$O/head-LayerRegion.cpp"
T="Scenario: Top solid infill of a narrow cavity floor is not printed in mid-air"
G="Scenario: Top solid infill of a narrow top resting on perimeters is printed"
TAGS="[Shells],[Fill],[Perimeters],[Bridging],[SpeedLimits],[PrintObject],[Layers],[Multi]"
L=$PWD/$B/src/slic3r-app-launcher/slic3r-app-launcher
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
COMMON=(--no-binary-gcode --arc-fitting disabled)
MODELS=(
  tests/data/cube_with_hole.obj
  tests/data/cube_with_concave_hole.obj
  tests/data/sloping_hole.obj
  tests/data/two_hollow_squares.obj
  tests/data/extruder_idler.obj
  tests/data/frog_legs.obj
  tests/data/ipadstand.obj
  tests/data/pyramid.obj
  tests/data/A.obj
  "$EV/models/cube_with_sliver.stl"
  "$EV/models/roof_on_block.obj"
)
slice_all() { # side
  local side=$1
  export HOME=$PWD/$O/home
  for dens in 0% 15%; do
    "$L" "${COMMON[@]}" --fill-density $dens --export-gcode -o "$O/$side/duck-${dens%\%}.gcode" "$DUCK" > "$O/$side/duck-${dens%\%}.log" 2>&1
    echo "slice $side duck $dens rc=$?"
    for m in "${MODELS[@]}"; do
      n=$(basename "${m%.*}")-${dens%\%}
      "$L" "${MK4[@]}" "${COMMON[@]}" --fill-density $dens --export-gcode -o "$O/$side/$n.gcode" "$m" > "$O/$side/$n.log" 2>&1
      echo "slice $side $n rc=$?"
    done
  done
}
run_test() { # name file
  $B/tests/fff_print/fff_print_tests "$1" 2>&1 | grep -vE "^Randomness|^Filters" | tail -12 | tee "$2"
}

cmake --build $B -j8 --target all 2>&1 | grep -E "error|FAILED" && exit 1
run_test "$T" "$O/reproducer-on-head.txt"
run_test "$G" "$O/guard-on-head.txt"
$B/tests/fff_print/fff_print_tests "$TAGS" 2>&1 | tail -4 | tee "$O/fff-print-tags-on-head.txt"
ctest --test-dir $B -j4 --output-on-failure > "$O/ctest-on-head.txt" 2>&1; echo "ctest rc=$?"
slice_all head

cp "$BASE_LR" $LR; touch $LR
cmake --build $B -j8 --target fff_print_tests slic3r-app-launcher 2>&1 | grep -E "error|FAILED" && exit 1
run_test "$T" "$O/reproducer-on-master.txt"
run_test "$G" "$O/guard-on-master.txt"
slice_all master

cp "$FIRST_LR" $LR; touch $LR
cmake --build $B -j8 --target fff_print_tests 2>&1 | grep -E "error|FAILED" && exit 1
run_test "$G" "$O/guard-on-200d768445.txt"

cp "$O/head-LayerRegion.cpp" $LR; touch $LR
# Then: python3 role_table.py out/master out/head; role_diff_by_layer.py out/master out/head 16.2;
# render_duck.py 16.2 105 110.5 115 120.5 duck-z16.2.png master=out/master/duck-0.gcode fix=out/head/duck-0.gcode

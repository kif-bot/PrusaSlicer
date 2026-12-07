#!/bin/sh
# --load of PrusaSlicer 2.x configurations with the CLI of this workdir's build.
cd "$(dirname "$0")"
L=../build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
rm -rf out dd; mkdir -p out dd
run() {
  echo "\$ slic3r-app-launcher $*"
  "$L" --datadir dd "$@" > out/run.log 2>&1
  rc=$?
  grep -v -e "^[0-9]* => " -e "DBus\|Dbus" out/run.log
  echo "exit=$rc"; echo
}
run --load legacy_2_9_7_mk4s_e2e.ini --export-gcode -o out/e2e.gcode cube.stl
run --load legacy_2_9_7_mk4s_full.ini --load print.ini --export-gcode -o out/two.gcode cube.stl
run --load legacy_2_9_7_mk4s.gcode --export-gcode -o out/from-gcode.gcode cube.stl
run --load legacy_2_9_7_mk4s.bgcode --export-gcode -o out/from-bgcode.gcode cube.stl
for f in out/e2e.gcode out/two.gcode out/from-gcode.gcode out/from-bgcode.gcode; do
  [ -f "$f" ] && { echo "$f:"; grep -E "^; (layer_height|perimeters|retract_length|fill_pattern|seam_position|filament_change_time) = " "$f"; grep -cE "^G1 E-\.77|^G1 E-\.7 " "$f" | sed 's/^/retractions of 0.7x mm: /'; } || echo "$f: not written"
done

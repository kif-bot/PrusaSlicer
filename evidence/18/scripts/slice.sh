# usage: slice.sh <out-dir> <name>...: slice e18/m/<name>.3mf with master (launcher) and 2.9.7
O=$1; shift; mkdir -p $O; export HOME=$PWD/$O/home; mkdir -p $HOME
L=build-u26/src/slic3r-app-launcher/slic3r-app-launcher; P=e18/prusa-slicer-297
for n in "$@"; do
  ( timeout 1800 $L --export-gcode e18/m/$n.3mf --output $O/$n-master.gcode > $O/$n-master.log 2>&1; echo "== $n master rc=$?" ) &
  ( timeout 1800 $P --no-binary-gcode --export-gcode e18/m/$n.3mf --output $O/$n-297.gcode > $O/$n-297.log 2>&1; echo "== $n 297 rc=$?" ) &
  wait
done

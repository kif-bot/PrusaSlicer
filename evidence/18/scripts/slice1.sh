# usage: slice1.sh <out-dir> <bin: master|297> <name> <model> [args...]
O=$1; B=$2; N=$3; M=$4; shift 4; mkdir -p $O; export HOME=$PWD/$O/home-$N; mkdir -p $HOME
if [ $B = master ]; then X=build-u26/src/slic3r-app-launcher/slic3r-app-launcher; else X="e18/prusa-slicer-297 --no-binary-gcode"; fi
timeout 1800 $X "$@" --export-gcode $M --output $O/$N.gcode > $O/$N.log 2>&1; echo "== $N rc=$?"

# usage: corpus.sh <out-dir> [fix]: slice the #169 corpus with the launcher of build-u26
O=$1; mkdir -p $O
L=build-u26/src/slic3r-app-launcher/slic3r-app-launcher
run() { n=$1; shift; export HOME=$PWD/$O/home-$n; mkdir -p $HOME; timeout 1800 $L "$@" --output $O/$n.gcode > $O/$n.log 2>&1; echo "== $n rc=$?"; }
for n in i169 i168 i171 i172 i170-vlh-range; do run $n --export-gcode c169/m/$n.3mf & done; wait
run overhang-angle30 --fill-angle 30 --export-gcode tests/data/overhang.obj &
run upsidedown-angle30 --fill-angle 30 --ironing --export-gcode tests/data/A_upsidedown.obj &
wait
if [ "$2" = fix ]; then
  run i169-solid45 --solid-fill-angle 45 --export-gcode c169/m/i169.3mf &
  run upsidedown-angle30-solid75 --fill-angle 30 --solid-fill-angle 75 --ironing --export-gcode tests/data/A_upsidedown.obj &
  wait
fi

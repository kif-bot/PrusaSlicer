# usage: corpus.sh <out-dir>: slice the #171 corpus with the launcher of build-u26
O=$1; mkdir -p $O
L=build-u26/src/slic3r-app-launcher/slic3r-app-launcher
run() { n=$1; shift; export HOME=$PWD/$O/home-$n; mkdir -p $HOME; timeout 1800 $L "$@" --output $O/$n.gcode > $O/$n.log 2>&1; echo "== $n rc=$?"; }
run i168 --export-gcode c171/m/i168.3mf &
run i171 --export-gcode c171/m/i171.3mf &
run i172 --export-gcode c171/m/i172.3mf &
wait
for p in adaptivecubic supportcubic; do
  run overhang-$p --fill-pattern $p --fill-density 15% --export-gcode tests/data/overhang.obj &
  run upsidedown-$p --fill-pattern $p --fill-density 20% --export-gcode tests/data/A_upsidedown.obj &
  wait
done
